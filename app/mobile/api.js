import AsyncStorage from '@react-native-async-storage/async-storage';

// Backend base URL. Set EXPO_PUBLIC_API_URL in mobile/.env (see .env.example).
export const API_URL = (process.env.EXPO_PUBLIC_API_URL || 'http://localhost:5000').replace(/\/$/, '');

const SESSION_KEY = 'vespaguard.session';
let token = null;
let onExpired = () => {};

async function request(path, options = {}) {
  const sent = token;
  let res;
  try {
    res = await fetch(`${API_URL}${path}`, {
      ...options,
      headers: {
        'Content-Type': 'application/json',
        ...(sent ? { Authorization: `Bearer ${sent}` } : {}),
        ...options.headers,
      },
    });
  } catch {
    throw new Error('Brak połączenia z serwerem');
  }
  // Our session was revoked on the server (not a wrong password on the login screen).
  if (res.status === 401 && sent && sent === token) onExpired();
  if (res.status === 204) return null;
  const body = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(body.error || `Błąd serwera (${res.status})`);
  return body;
}

/** The saved login ({token, user}); survives app restarts. */
export const session = {
  async load() {
    try {
      const saved = JSON.parse(await AsyncStorage.getItem(SESSION_KEY));
      token = saved?.token ?? null;
      return token ? saved : null;
    } catch {
      return null;
    }
  },
  async save(s) {
    token = s.token;
    try { await AsyncStorage.setItem(SESSION_KEY, JSON.stringify(s)); } catch {}
  },
  async clear() {
    token = null;
    try { await AsyncStorage.removeItem(SESSION_KEY); } catch {}
  },
  onExpired(fn) { onExpired = fn; },
};

const hive = (id) => `/api/hives/${encodeURIComponent(id)}`;
const post = (path, body) => request(path, { method: 'POST', body: body && JSON.stringify(body) });

export const api = {
  register: (username, password) => post('/api/auth/register', { username, password }),
  login: (username, password) => post('/api/auth/login', { username, password }),
  logout: () => post('/api/auth/logout'),

  listHives: () => request('/api/hives'),
  createHive: (h) => post('/api/hives', h),
  updateHive: (id, h) => request(hive(id), { method: 'PUT', body: JSON.stringify(h) }),
  getLogs: (id) => request(`${hive(id)}/logs`),

  /** "I'm taking care of this alarm" (also takes it over from someone else). */
  claim: (id) => post(`${hive(id)}/claim`),
  release: (id) => request(`${hive(id)}/claim`, { method: 'DELETE' }),
};
