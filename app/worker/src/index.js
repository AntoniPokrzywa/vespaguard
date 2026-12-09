// VespaGuard API on Cloudflare Workers + D1. Same contract as backend/API.md.

const CORS = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, PUT, DELETE, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, Authorization",
  "Access-Control-Max-Age": "86400",
};

class HttpError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { "Content-Type": "application/json", ...CORS },
  });

const nowIso = () => new Date().toISOString().replace(/\.\d{3}Z$/, "Z");
const minutes = (value, fallback) => {
  const n = parseInt(value ?? "", 10);
  return Number.isFinite(n) && n >= 0 ? n : fallback;
};

async function readBody(request) {
  try {
    const body = await request.json();
    return body && typeof body === "object" && !Array.isArray(body) ? body : {};
  } catch {
    return {};
  }
}

const clean = (data, key) => (data[key] == null ? "" : String(data[key]).trim());
const isInt = (v) => typeof v === "number" && Number.isInteger(v);
const isUnique = (e) => /UNIQUE constraint failed/i.test(String(e?.message ?? e));

// ---- auth ------------------------------------------------------------------
// Username + password accounts in D1. Passwords are stored as salted PBKDF2-SHA256 hashes,
// sessions as the SHA-256 of a random bearer token (the token itself is never stored).

const PBKDF2_ITERATIONS = 100_000; // the Workers runtime caps PBKDF2 at 100k iterations
const enc = new TextEncoder();
const b64 = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf)));
const unb64 = (str) => Uint8Array.from(atob(str), (c) => c.charCodeAt(0));
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, "0")).join("");
const sha256 = async (str) => hex(await crypto.subtle.digest("SHA-256", enc.encode(str)));

async function pbkdf2(password, salt, iterations) {
  const key = await crypto.subtle.importKey("raw", enc.encode(password), "PBKDF2", false, ["deriveBits"]);
  return new Uint8Array(await crypto.subtle.deriveBits({ name: "PBKDF2", hash: "SHA-256", salt, iterations }, key, 256));
}

async function hashPassword(password) {
  const salt = crypto.getRandomValues(new Uint8Array(16));
  return `pbkdf2$${PBKDF2_ITERATIONS}$${b64(salt)}$${b64(await pbkdf2(password, salt, PBKDF2_ITERATIONS))}`;
}

async function verifyPassword(password, stored) {
  const [scheme, iterations, salt, hash] = String(stored).split("$");
  if (scheme !== "pbkdf2") return false;
  const actual = await pbkdf2(password, unb64(salt), parseInt(iterations, 10));
  const expected = unb64(hash);
  return actual.length === expected.length && crypto.subtle.timingSafeEqual(actual, expected);
}

async function createSession(env, user) {
  const token = hex(crypto.getRandomValues(new Uint8Array(32)));
  await env.DB.prepare("INSERT INTO sessions (token_hash, user_id, created_at) VALUES (?, ?, ?)")
    .bind(await sha256(token), user.id, nowIso())
    .run();
  return { token, user: { id: user.id, username: user.username } };
}

const bearer = (request) => /^Bearer\s+(\S+)$/i.exec(request.headers.get("Authorization") ?? "")?.[1] ?? null;

/** The logged-in user ({id, username}) or a 401. */
async function requireUser(request, env) {
  const token = bearer(request);
  const user = token
    ? await env.DB.prepare(
        "SELECT u.id, u.username FROM sessions s JOIN users u ON u.id = s.user_id WHERE s.token_hash = ?",
      )
        .bind(await sha256(token))
        .first()
    : null;
  if (!user) throw new HttpError(401, "Zaloguj się, aby kontynuować");
  return user;
}

const credentials = (data) => ({
  username: clean(data, "username"),
  password: typeof data.password === "string" ? data.password : "",
});

async function register(request, env) {
  const { username, password } = credentials(await readBody(request));
  if (!/^[\p{L}\p{N}._-]{3,32}$/u.test(username)) {
    throw new HttpError(400, "Nazwa użytkownika: 3–32 znaki (litery, cyfry, . _ -)");
  }
  if (password.length < 6 || password.length > 200) {
    throw new HttpError(400, "Hasło musi mieć co najmniej 6 znaków");
  }
  let user;
  try {
    user = await env.DB.prepare(
      "INSERT INTO users (username, password_hash, created_at) VALUES (?, ?, ?) RETURNING id, username",
    )
      .bind(username, await hashPassword(password), nowIso())
      .first();
  } catch (e) {
    if (isUnique(e)) throw new HttpError(409, "Ta nazwa użytkownika jest już zajęta");
    throw e;
  }
  return json(await createSession(env, user), 201);
}

async function login(request, env) {
  const { username, password } = credentials(await readBody(request));
  const user = username
    ? await env.DB.prepare("SELECT id, username, password_hash FROM users WHERE username = ?").bind(username).first()
    : null;
  if (!user || !(await verifyPassword(password, user.password_hash))) {
    throw new HttpError(401, "Nieprawidłowa nazwa użytkownika lub hasło");
  }
  return json(await createSession(env, user));
}

async function logout(request, env) {
  const token = bearer(request);
  if (token) await env.DB.prepare("DELETE FROM sessions WHERE token_hash = ?").bind(await sha256(token)).run();
  return new Response(null, { status: 204, headers: CORS });
}

// ---- hive view -------------------------------------------------------------

const HIVE_SELECT = `
  SELECT h.id, h.name, h.lat, h.lng,
    (SELECT alert FROM events e WHERE e.hive_id = h.id ORDER BY ts DESC, id DESC LIMIT 1) AS ev_alert,
    (SELECT ts    FROM events e WHERE e.hive_id = h.id ORDER BY ts DESC, id DESC LIMIT 1) AS ev_ts,
    hl.ts AS hl_ts, hl.battery, hl.rssi,
    d.ts AS dismissed_ts
  FROM hives h
  LEFT JOIN health hl ON hl.hive_id = h.id
  LEFT JOIN dismissals d ON d.hive_id = h.id`;

/** The alarm as the node reports it: latest event is an alert and (if ALERT_TTL_MINUTES > 0) recent enough. */
function alarmOn(row, env) {
  const ttl = minutes(env.ALERT_TTL_MINUTES, 5) * 60_000;
  return row.ev_alert === 1 && (ttl === 0 || Date.now() - Date.parse(row.ev_ts) <= ttl);
}

/**
 * alert       = the node's alarm is on AND nobody has swiped it away yet
 * last        = time of latest detection event
 * last_health = time of latest health ping
 * last_seen   = latest sign of life (event or health ping); online = recent last_seen
 */
function hiveJson(row, env) {
  const now = Date.now();
  const offlineAfter = minutes(env.OFFLINE_AFTER_MINUTES, 10) * 60_000;
  const seen = [row.ev_ts, row.hl_ts].filter(Boolean);
  const lastSeen = seen.length ? seen.reduce((a, b) => (a > b ? a : b)) : null; // same-format ISO strings sort chronologically
  return {
    id: row.id,
    name: row.name,
    lat: row.lat,
    lng: row.lng,
    alert: alarmOn(row, env) && !row.dismissed_ts,
    last: row.ev_ts ?? null,
    last_seen: lastSeen,
    online: lastSeen !== null && now - Date.parse(lastSeen) <= offlineAfter,
    last_health: row.hl_ts ?? null, // time of the latest health ping
    battery: row.battery ?? null,
    rssi: row.rssi ?? null,
  };
}

async function getHiveRow(env, id) {
  const row = await env.DB.prepare(`${HIVE_SELECT} WHERE h.id = ?`).bind(id).first();
  if (!row) throw new HttpError(404, "Nie znaleziono ula");
  return row;
}

const getHive = async (env, id) => hiveJson(await getHiveRow(env, id), env);

// ---- handlers --------------------------------------------------------------

async function listHives(env) {
  const { results } = await env.DB.prepare(`${HIVE_SELECT} ORDER BY h.rowid`).all();
  return json(results.map((r) => hiveJson(r, env)));
}

async function createHive(request, env) {
  const data = await readBody(request);
  const id = clean(data, "id");
  if (!id) throw new HttpError(400, "ID ula jest wymagane");
  try {
    await env.DB.prepare("INSERT INTO hives (id, name, lat, lng) VALUES (?, ?, ?, ?)")
      .bind(id, clean(data, "name"), clean(data, "lat"), clean(data, "lng"))
      .run();
  } catch (e) {
    if (isUnique(e)) throw new HttpError(409, "Ul o takim ID już istnieje");
    throw e;
  }
  return json(await getHive(env, id), 201);
}

async function updateHive(request, env, id) {
  await getHive(env, id);
  const data = await readBody(request);
  const newId = clean(data, "id") || id;
  try {
    // events/health follow a renamed id through ON UPDATE CASCADE.
    await env.DB.prepare("UPDATE hives SET id = ?, name = ?, lat = ?, lng = ? WHERE id = ?")
      .bind(newId, clean(data, "name"), clean(data, "lat"), clean(data, "lng"), id)
      .run();
  } catch (e) {
    if (isUnique(e)) throw new HttpError(409, "Ul o takim ID już istnieje");
    throw e;
  }
  return json(await getHive(env, newId));
}

async function deleteHive(env, id) {
  await getHive(env, id);
  await env.DB.prepare("DELETE FROM hives WHERE id = ?").bind(id).run();
  return new Response(null, { status: 204, headers: CORS });
}

async function hiveLogs(env, id, url) {
  await getHive(env, id);
  const n = parseInt(url.searchParams.get("limit") ?? "50", 10);
  const limit = Math.max(1, Math.min(Number.isFinite(n) ? n : 50, 500));
  const { results } = await env.DB.prepare(
    "SELECT alert, ts FROM events WHERE hive_id = ? ORDER BY ts DESC, id DESC LIMIT ?",
  )
    .bind(id, limit)
    .all();
  return json(results.map((r) => ({ alert: r.alert === 1, ts: r.ts })));
}

/** Clear a hive's event history. An alarm in progress is not history yet: its latest event stays. */
async function clearLogs(env, id) {
  const keepLatest = alarmOn(await getHiveRow(env, id), env)
    ? " AND id <> (SELECT id FROM events WHERE hive_id = ?1 ORDER BY ts DESC, id DESC LIMIT 1)"
    : "";
  await env.DB.prepare(`DELETE FROM events WHERE hive_id = ?1${keepLatest}`).bind(id).run();
  return new Response(null, { status: 204, headers: CORS });
}

async function addHealth(request, env, id) {
  await getHive(env, id);
  const data = await readBody(request);
  const values = {};
  for (const key of ["battery", "rssi"]) {
    const v = data[key];
    if (v != null && !isInt(v)) throw new HttpError(400, `Pole "${key}" musi być liczbą całkowitą`);
    values[key] = v ?? null;
  }
  if (values.battery !== null && (values.battery < 0 || values.battery > 100)) {
    throw new HttpError(400, 'Pole "battery" musi być w zakresie 0-100');
  }
  const ts = nowIso();
  await env.DB.prepare(
    `INSERT INTO health (hive_id, ts, battery, rssi) VALUES (?, ?, ?, ?)
     ON CONFLICT(hive_id) DO UPDATE SET ts = excluded.ts, battery = excluded.battery, rssi = excluded.rssi`,
  )
    .bind(id, ts, values.battery, values.rssi)
    .run();
  return json({ ts, ...values }, 201);
}

async function addEvent(request, env, id) {
  const row = await getHiveRow(env, id);
  const data = await readBody(request);
  if (typeof data.alert !== "boolean") throw new HttpError(400, 'Pole "alert" (boolean) jest wymagane');
  const ts = nowIso();
  const statements = [
    env.DB.prepare("INSERT INTO events (hive_id, alert, ts) VALUES (?, ?, ?)").bind(id, data.alert ? 1 : 0, ts),
  ];
  // A swipe closes one alarm: forget it when that alarm ends or a fresh one starts,
  // while repeats of the same alarm (hornet still there) stay closed.
  if (!data.alert || !alarmOn(row, env)) {
    statements.push(env.DB.prepare("DELETE FROM dismissals WHERE hive_id = ?").bind(id));
  }
  await env.DB.batch(statements);
  return json({ alert: data.alert, ts }, 201);
}

/** Swipe: the current alarm disappears for everyone until a new one starts. */
async function dismissAlarm(env, id, user) {
  if (!alarmOn(await getHiveRow(env, id), env)) throw new HttpError(409, "Ten ul nie ma aktywnego alarmu");
  await env.DB.prepare("INSERT INTO dismissals (hive_id, user_id, ts) VALUES (?, ?, ?) ON CONFLICT(hive_id) DO NOTHING")
    .bind(id, user.id, nowIso())
    .run();
  return json(await getHive(env, id));
}

// ---- routing ---------------------------------------------------------------

async function route(request, env) {
  const url = new URL(request.url);
  const method = request.method;
  const parts = url.pathname.split("/").filter(Boolean).map(decodeURIComponent);

  if (parts.length === 0 && method === "GET") {
    await env.DB.prepare("SELECT 1").first();
    return json({ status: "ok" });
  }
  if (parts[0] === "api" && parts[1] === "auth" && parts.length === 3) {
    const action = parts[2];
    if (action === "register" && method === "POST") return register(request, env);
    if (action === "login" && method === "POST") return login(request, env);
    if (action === "logout" && method === "POST") return logout(request, env);
    if (action === "me" && method === "GET") return json(await requireUser(request, env));
  }
  if (parts[0] === "api" && parts[1] === "hives") {
    const id = parts[2];
    const sub = parts[3];
    // Hive nodes have no credentials: registration, heartbeats and events stay open.
    if (parts.length === 2 && method === "POST") return createHive(request, env);
    if (parts.length === 4 && sub === "health" && method === "POST") return addHealth(request, env, id);
    if (parts.length === 4 && sub === "events" && method === "POST") return addEvent(request, env, id);
    // Everything else is for logged-in app users.
    const user = await requireUser(request, env);
    if (parts.length === 2) {
      if (method === "GET") return listHives(env);
    } else if (parts.length === 3) {
      if (method === "GET") return json(await getHive(env, id));
      if (method === "PUT") return updateHive(request, env, id);
      if (method === "DELETE") return deleteHive(env, id);
    } else if (parts.length === 4) {
      if (sub === "logs" && method === "GET") return hiveLogs(env, id, url);
      if (sub === "logs" && method === "DELETE") return clearLogs(env, id);
      if (sub === "dismiss" && method === "POST") return dismissAlarm(env, id, user);
    }
  }
  throw new HttpError(404, "Nie znaleziono");
}

export default {
  async fetch(request, env) {
    if (request.method === "OPTIONS") return new Response(null, { status: 204, headers: CORS });
    try {
      return await route(request, env);
    } catch (e) {
      if (e instanceof HttpError) return json({ error: e.message }, e.status);
      console.error(e);
      return json({ error: "Błąd serwera" }, 500);
    }
  },
};
