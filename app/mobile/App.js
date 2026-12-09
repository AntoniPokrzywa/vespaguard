import { useCallback, useEffect, useRef, useState } from 'react';
import { Animated, Platform, RefreshControl, ScrollView, StyleSheet, View } from 'react-native';
import {
  ActivityIndicator, Button, Dialog, FAB, IconButton, PaperProvider, Portal, Surface, Text, TextInput, TouchableRipple,
} from 'react-native-paper';
import { SafeAreaProvider, useSafeAreaInsets } from 'react-native-safe-area-context';
import { StatusBar } from 'expo-status-bar';
import { MaterialCommunityIcons as Icon } from '@expo/vector-icons';
import { Inter_400Regular, Inter_600SemiBold, Inter_700Bold, useFonts } from '@expo-google-fonts/inter';
import { api, session } from './api';
import HiveMap from './HiveMap';
import SwipeButton from './SwipeButton';
import { C, STATUS, ago, batteryIcon, coordsOf, fmtClock, fmtDate, rssiQuality, statusOf, theme } from './theme';

const POLL_MS = 5000;

// ---- small pieces ----------------------------------------------------------

/** Gently pulses its children (used for alarms). */
function Pulse({ children, style }) {
  const v = useRef(new Animated.Value(1)).current;
  useEffect(() => {
    const native = Platform.OS !== 'web';
    const loop = Animated.loop(
      Animated.sequence([
        Animated.timing(v, { toValue: 0.35, duration: 700, useNativeDriver: native }),
        Animated.timing(v, { toValue: 1, duration: 700, useNativeDriver: native }),
      ]),
    );
    loop.start();
    return () => loop.stop();
  }, [v]);
  return <Animated.View style={[style, { opacity: v }]}>{children}</Animated.View>;
}

function Notice({ icon = 'alert-circle-outline', text, tone = 'alert', onRetry, style }) {
  const fg = tone === 'alert' ? C.alert : C.muted;
  return (
    <Surface style={[s.notice, { backgroundColor: tone === 'alert' ? C.alertBg : C.offBg }, style]} elevation={0}>
      <Icon name={icon} size={22} color={fg} />
      <Text variant="bodyMedium" style={{ color: fg, flex: 1 }}>{text}</Text>
      {onRetry && <Button compact onPress={onRetry} textColor={fg}>Ponów</Button>}
    </Surface>
  );
}

function PrimaryButton({ children, loading, disabled, onPress, style }) {
  return (
    <Button
      mode="contained"
      onPress={onPress}
      loading={loading}
      disabled={disabled}
      buttonColor={C.honey}
      textColor={C.ink}
      style={[s.btn, style]}
      contentStyle={s.btnContent}
      labelStyle={s.btnLabel}
    >
      {children}
    </Button>
  );
}

function Input({ label, hint, style, ...props }) {
  return (
    <View style={[{ flex: 1 }, style]}>
      <TextInput
        mode="outlined"
        label={label}
        dense
        outlineColor={C.line}
        activeOutlineColor={C.honeyDark}
        outlineStyle={{ borderRadius: 12 }}
        style={s.input}
        {...props}
      />
      {hint ? <Text variant="bodySmall" style={s.hint}>{hint}</Text> : null}
    </View>
  );
}

function TopBar({ title, subtitle, onBack }) {
  return (
    <View style={s.topBar}>
      <IconButton icon="arrow-left" size={24} iconColor={C.ink} onPress={onBack} style={{ marginLeft: -8 }} />
      <View style={{ flex: 1 }}>
        <Text variant="titleLarge" numberOfLines={1}>{title}</Text>
        {subtitle ? <Text variant="bodySmall" style={s.muted}>{subtitle}</Text> : null}
      </View>
    </View>
  );
}

// ---- closing an alarm ------------------------------------------------------

/** Swipe to close the alarm: it disappears for everyone until a new one starts. */
function DismissAlarm({ hive, onDismiss, onDark }) {
  const [err, setErr] = useState(null);
  const dismiss = async () => {
    setErr(null);
    try { await onDismiss(hive.id); } catch (e) { setErr(e.message); }
  };
  const sub = onDark ? 'rgba(255,255,255,0.85)' : C.muted;
  return (
    <View>
      <SwipeButton
        label="Przesuń, aby zamknąć alarm"
        onSwipe={dismiss}
        colors={onDark
          ? { track: 'rgba(255,255,255,0.2)', knob: '#fff', icon: C.alert, text: '#fff' }
          : { track: C.honeySoft, knob: C.honey, icon: C.ink, text: C.ink }}
      />
      <Text variant="bodySmall" style={{ color: sub, marginTop: 6, textAlign: 'center' }}>
        Alarm zniknie u wszystkich opiekunów.
      </Text>
      {err && <Text variant="bodySmall" style={{ color: onDark ? '#fff' : C.ink, marginTop: 6 }}>{err}</Text>}
    </View>
  );
}

// ---- list screen -----------------------------------------------------------

function Brand({ user, onLogout }) {
  return (
    <View style={s.brand}>
      <View style={s.logo}>
        <Icon name="beehive-outline" size={26} color={C.ink} />
      </View>
      <View style={{ flex: 1 }}>
        <Text variant="headlineSmall" numberOfLines={1}>VespaGuard</Text>
        <Text variant="bodySmall" style={s.muted}>Ochrona Twoich uli przed szerszeniami</Text>
      </View>
      {user && (
        <View style={s.userBox}>
          <IconButton icon="logout" size={20} iconColor={C.muted} onPress={onLogout} accessibilityLabel="Wyloguj" style={{ margin: 0 }} />
          <Text variant="labelSmall" style={s.muted} numberOfLines={1}>{user.username}</Text>
        </View>
      )}
    </View>
  );
}

/** Alarm takes over the top of the screen; swipe to close it. */
function AlertHero({ alerts, onDismiss, onOpen }) {
  const single = alerts.length === 1;
  return (
    <View style={s.alertHero}>
      <View style={s.alertHeroIcon}>
        <Pulse style={s.alertHalo} />
        <Icon name="alert" size={32} color="#fff" />
      </View>
      <Text variant="labelLarge" style={s.alertKicker}>ALARM</Text>
      <Text variant="headlineMedium" style={s.alertTitle}>
        {single ? 'Wykryto szerszenia' : `Wykryto szerszenie w ${alerts.length} ulach`}
      </Text>
      {alerts.map((h) => (
        <View key={h.id} style={!single && s.alertHive}>
          <View style={s.alertHiveHead}>
            <Text variant="bodyLarge" style={[s.alertSub, { flex: 1 }]} numberOfLines={1}>
              {h.name || h.id}{h.last ? ` · ${ago(h.last)}` : ''}
            </Text>
            {!single && <Button compact textColor="#fff" onPress={() => onOpen(h.id)} labelStyle={s.btnLabel}>Zobacz</Button>}
          </View>
          <View style={{ marginTop: 14 }}>
            <DismissAlarm hive={h} onDismiss={onDismiss} onDark />
          </View>
        </View>
      ))}
      {single && (
        <Button
          mode="contained"
          buttonColor="#fff"
          textColor={C.alert}
          style={[s.btn, { marginTop: 16, alignSelf: 'stretch' }]}
          contentStyle={s.btnContent}
          labelStyle={s.btnLabel}
          onPress={() => onOpen(alerts[0].id)}
        >
          Zobacz ul
        </Button>
      )}
    </View>
  );
}

function Summary({ hives }) {
  const offline = hives.filter((h) => !h.online);
  let tone = 'safe';
  let title = 'Wszystkie ule są bezpieczne';
  let sub = `${hives.length} ${hives.length === 1 ? 'ul' : 'uli'} pod ochroną`;
  if (offline.length) {
    tone = 'offline';
    title = offline.length === hives.length ? 'Brak sygnału z uli' : 'Część uli bez sygnału';
    sub = offline.map((h) => h.name || h.id).join(', ');
  }
  const st = STATUS[tone];
  return (
    <View style={[s.summary, { backgroundColor: st.bg }]}>
      <View style={[s.summaryIcon, { backgroundColor: st.fg }]}>
        <Icon name={st.icon} size={22} color="#fff" />
      </View>
      <View style={{ flex: 1 }}>
        <Text variant="titleMedium" style={{ color: st.fg }}>{title}</Text>
        <Text variant="bodySmall" style={{ color: st.fg, opacity: 0.85 }} numberOfLines={2}>{sub}</Text>
      </View>
    </View>
  );
}

function HiveCard({ hive, onPress }) {
  const status = statusOf(hive);
  const st = STATUS[status];
  const isAlert = status === 'alert';
  const seen = ago(hive.last_health);
  return (
    <Surface style={[s.card, isAlert && s.cardAlert]} elevation={0}>
      <TouchableRipple onPress={onPress} borderless style={s.cardTouch} rippleColor="rgba(0,0,0,0.06)">
        <View style={s.cardRow}>
          <View style={[s.avatar, { backgroundColor: st.bg }]}>
            <Icon name={st.icon} size={24} color={st.fg} />
          </View>
          <View style={{ flex: 1, gap: 1 }}>
            <Text variant="titleMedium" numberOfLines={1}>{hive.name || hive.id}</Text>
            <Text variant="labelLarge" style={{ color: st.fg }} numberOfLines={1}>{st.label}</Text>
            <Text variant="bodySmall" style={s.muted} numberOfLines={1}>
              {hive.id} · {seen ? `healthcheck ${seen}` : 'brak healthchecku'}
            </Text>
          </View>
          <Icon name="chevron-right" size={22} color={C.muted} />
        </View>
      </TouchableRipple>
    </Surface>
  );
}

/** Where the hives are. Hives without coordinates are named under the map. */
function MapSection({ hives, onOpen }) {
  const missing = hives.filter((h) => !coordsOf(h));
  return (
    <>
      <Text variant="labelLarge" style={s.sectionLabel}>MAPA ULI</Text>
      {missing.length === hives.length ? (
        <Notice
          tone="muted"
          icon="map-marker-off-outline"
          text="Żaden ul nie ma jeszcze współrzędnych. Uzupełnij je w szczegółach ula, a pojawi się tutaj."
          style={{ marginTop: 0 }}
        />
      ) : (
        <>
          <HiveMap hives={hives} onOpen={onOpen} style={s.map} />
          {missing.length > 0 && (
            <Text variant="bodySmall" style={[s.muted, { marginTop: 8 }]}>
              Bez współrzędnych: {missing.map((h) => h.name || h.id).join(', ')}
            </Text>
          )}
        </>
      )}
    </>
  );
}

function Empty({ onAdd }) {
  return (
    <View style={s.empty}>
      <View style={s.emptyIcon}><Icon name="beehive-outline" size={40} color={C.honeyDark} /></View>
      <Text variant="titleLarge" style={{ marginTop: 16 }}>Nie masz jeszcze uli</Text>
      <Text variant="bodyMedium" style={[s.muted, { textAlign: 'center', marginTop: 6 }]}>
        Dodaj pierwszy ul, aby zacząć go monitorować.
      </Text>
      <PrimaryButton onPress={onAdd} style={{ marginTop: 20, alignSelf: 'center' }}>Dodaj ul</PrimaryButton>
    </View>
  );
}

function List({ hives, me, onDismiss, error, refreshing, onRefresh, onOpen, onAdd, onLogout }) {
  const insets = useSafeAreaInsets();
  // Only alarms nobody has taken yet get the banner; once someone is on it, it's gone.
  const alerts = (hives || []).filter((h) => statusOf(h) === 'alert');
  return (
    <View style={{ flex: 1 }}>
      <ScrollView
        contentContainerStyle={s.scroll}
        refreshControl={<RefreshControl refreshing={refreshing} onRefresh={onRefresh} tintColor={C.honeyDark} colors={[C.honeyDark]} />}
      >
        <Brand user={me} onLogout={onLogout} />
        {error && <Notice text={error} onRetry={onRefresh} />}
        {hives === null && !error && <ActivityIndicator color={C.honeyDark} style={{ marginTop: 48 }} />}
        {hives && hives.length > 0 && (
          <>
            {alerts.length > 0 ? <AlertHero alerts={alerts} onDismiss={onDismiss} onOpen={onOpen} /> : <Summary hives={hives} />}
            <MapSection hives={hives} onOpen={onOpen} />
            <Text variant="labelLarge" style={s.sectionLabel}>TWOJE ULE</Text>
            <View style={{ gap: 12 }}>
              {hives.map((h) => <HiveCard key={h.id} hive={h} onPress={() => onOpen(h.id)} />)}
            </View>
          </>
        )}
        {hives && hives.length === 0 && !error && <Empty onAdd={onAdd} />}
      </ScrollView>
      {hives && hives.length > 0 && (
        <FAB
          icon="plus"
          label="Dodaj ul"
          onPress={onAdd}
          color={C.ink}
          style={[s.fab, { bottom: Math.max(insets.bottom, 12) + 12, backgroundColor: C.honey }]}
        />
      )}
    </View>
  );
}

// ---- add / details ---------------------------------------------------------

function AddHive({ onSave, onCancel }) {
  const [f, setF] = useState({ id: '', lat: '', lng: '', name: '' });
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState(null);
  const set = (k) => (v) => setF({ ...f, [k]: v });
  const submit = async () => {
    if (!f.id.trim() || busy) return;
    setBusy(true);
    setErr(null);
    try { await onSave(f); } catch (e) { setErr(e.message); setBusy(false); }
  };
  return (
    <View style={{ flex: 1 }}>
      <TopBar title="Dodaj nowy ul" onBack={onCancel} />
      <ScrollView contentContainerStyle={s.scroll} keyboardShouldPersistTaps="handled">
        <Surface style={s.panel} elevation={0}>
          <Input label="ID ula" placeholder="np. VG-0158" hint="Znajdziesz je na naklejce urządzenia." value={f.id} onChangeText={set('id')} autoCapitalize="characters" />
          <Input label="Nazwa (opcjonalnie)" placeholder="np. Ul przy sadzie" hint="Będzie widoczna na liście uli." value={f.name} onChangeText={set('name')} style={{ marginTop: 16 }} />
          <Text variant="labelLarge" style={[s.sectionLabel, { marginTop: 20 }]}>WSPÓŁRZĘDNE</Text>
          <View style={{ flexDirection: 'row', gap: 12 }}>
            <Input label="Szerokość" placeholder="50.0647" keyboardType="numeric" value={f.lat} onChangeText={set('lat')} />
            <Input label="Długość" placeholder="19.9450" keyboardType="numeric" value={f.lng} onChangeText={set('lng')} />
          </View>
        </Surface>
        {err && <Notice text={err} />}
        <PrimaryButton onPress={submit} loading={busy} disabled={busy || !f.id.trim()} style={{ marginTop: 20 }}>Dodaj ul</PrimaryButton>
        <Button onPress={onCancel} textColor={C.muted} style={{ marginTop: 4 }} labelStyle={s.btnLabel}>Anuluj</Button>
      </ScrollView>
    </View>
  );
}

function Stat({ icon, label, value, note }) {
  return (
    <View style={s.stat}>
      <Icon name={icon} size={22} color={C.honeyDark} />
      <View>
        <Text variant="titleMedium">{value}</Text>
        <Text variant="bodySmall" style={s.muted}>{note ? `${label} · ${note}` : label}</Text>
      </View>
    </View>
  );
}

/** Event history row. Detections use the calm orange, never the alarm red. */
function LogRow({ log, last }) {
  const alert = log.alert;
  return (
    <View style={[s.logRow, alert && { backgroundColor: C.detectRow }, !last && s.logDivider]}>
      <View style={[s.logIcon, { backgroundColor: alert ? C.detectBg : C.safeBg }]}>
        <Icon name={alert ? 'eye' : 'check'} size={16} color={alert ? C.detect : C.safe} />
      </View>
      <Text variant="bodyMedium" style={{ flex: 1, color: alert ? C.detect : C.ink, fontFamily: alert ? 'Inter_600SemiBold' : 'Inter_400Regular' }}>
        {alert ? 'Wykryto szerszenia' : 'UL bezpieczny'}
      </Text>
      <View style={{ alignItems: 'flex-end' }}>
        <Text variant="labelLarge" style={{ color: alert ? C.detect : C.ink }}>{fmtClock(log.ts)}</Text>
        <Text variant="bodySmall" style={s.muted}>{fmtDate(log.ts)}</Text>
      </View>
    </View>
  );
}

function Details({ hive, onDismiss, onSave, onBack }) {
  const [f, setF] = useState(hive);
  const [logs, setLogs] = useState(null);
  const [err, setErr] = useState(null);
  const [busy, setBusy] = useState(false);
  const [confirmClear, setConfirmClear] = useState(false);
  const [clearing, setClearing] = useState(false);
  const set = (k) => (v) => setF({ ...f, [k]: v });

  const loadLogs = useCallback(() => {
    api.getLogs(hive.id).then((l) => { setLogs(l); setErr(null); }).catch((e) => setErr(e.message));
  }, [hive.id]);
  useEffect(() => {
    loadLogs();
    const t = setInterval(loadLogs, POLL_MS);
    return () => clearInterval(t);
  }, [loadLogs]);

  const submit = async () => {
    if (busy) return;
    setBusy(true);
    setErr(null);
    try { await onSave(f); } catch (e) { setErr(e.message); setBusy(false); }
  };

  const clearLogs = async () => {
    setClearing(true);
    try {
      await api.clearLogs(hive.id);
      loadLogs();
    } catch (e) {
      setErr(e.message);
    } finally {
      setClearing(false);
      setConfirmClear(false);
    }
  };

  const status = statusOf(hive);
  const st = STATUS[status];
  const isAlert = status === 'alert';
  const seen = ago(hive.last_health);

  return (
    <View style={{ flex: 1 }}>
      <TopBar title={hive.name || hive.id} subtitle={`ID: ${hive.id}`} onBack={onBack} />
      <ScrollView contentContainerStyle={s.scroll} keyboardShouldPersistTaps="handled">
        <View style={[s.hero, { backgroundColor: st.bg }, isAlert && { borderColor: C.alertLine, borderWidth: 1 }]}>
          <View style={[s.heroIcon, { backgroundColor: st.fg }]}>
            <Icon name={st.icon} size={30} color="#fff" />
          </View>
          <View style={{ flex: 1, gap: 2 }}>
            <Text variant="titleLarge" style={{ color: st.fg }}>{st.label}</Text>
            <Text variant="bodyMedium" style={{ color: C.ink }}>
              {seen ? `Ostatni healthcheck: ${seen}` : 'Brak healthchecku od tego ula'}
            </Text>
          </View>
        </View>

        {hive.alert && (
          <Surface style={[s.panel, { marginTop: 12 }]} elevation={0}>
            <DismissAlarm hive={hive} onDismiss={onDismiss} />
          </Surface>
        )}

        <Surface style={s.statsPanel} elevation={0}>
          <Stat icon={batteryIcon(hive.battery)} label="Bateria" value={hive.battery == null ? '—' : `${hive.battery}%`} />
          <View style={s.statDivider} />
          <Stat icon="signal" label="Zasięg" value={hive.rssi == null ? '—' : `${hive.rssi} dBm`} note={rssiQuality(hive.rssi)} />
        </Surface>

        <Text variant="labelLarge" style={s.sectionLabel}>DANE ULA</Text>
        <Surface style={s.panel} elevation={0}>
          <View style={{ flexDirection: 'row', gap: 12 }}>
            <Input label="ID ula" value={f.id} onChangeText={set('id')} autoCapitalize="characters" />
            <Input label="Nazwa" value={f.name} onChangeText={set('name')} />
          </View>
          <View style={{ flexDirection: 'row', gap: 12, marginTop: 16 }}>
            <Input label="Szerokość" keyboardType="numeric" value={f.lat} onChangeText={set('lat')} />
            <Input label="Długość" keyboardType="numeric" value={f.lng} onChangeText={set('lng')} />
          </View>
        </Surface>
        <PrimaryButton onPress={submit} loading={busy} disabled={busy} style={{ marginTop: 16 }}>Zapisz zmiany</PrimaryButton>

        <View style={s.sectionRow}>
          <Text variant="labelLarge" style={[s.sectionLabel, { marginTop: 0, marginBottom: 0 }]}>HISTORIA ZDARZEŃ</Text>
          {logs && logs.length > 0 && (
            <Button compact icon="delete-outline" textColor={C.muted} onPress={() => setConfirmClear(true)} labelStyle={s.btnLabel}>
              Wyczyść historię
            </Button>
          )}
        </View>
        {err && <Notice text={err} />}
        {logs === null && !err && <ActivityIndicator color={C.honeyDark} style={{ marginTop: 12 }} />}
        {logs && logs.length === 0 && <Notice tone="muted" icon="history" text="Brak zdarzeń z tego ula." />}
        {logs && logs.length > 0 && (
          <Surface style={s.logPanel} elevation={0}>
            {logs.map((l, i) => <LogRow key={`${l.ts}-${i}`} log={l} last={i === logs.length - 1} />)}
          </Surface>
        )}
      </ScrollView>

      <Portal>
        <Dialog visible={confirmClear} onDismiss={() => !clearing && setConfirmClear(false)} style={s.dialog}>
          <Dialog.Title>Wyczyścić historię?</Dialog.Title>
          <Dialog.Content>
            <Text variant="bodyMedium">
              Zdarzenia tego ula zostaną usunięte dla wszystkich opiekunów. Tego nie da się cofnąć.
              {hive.alert ? ' Trwający alarm zostanie zachowany.' : ''}
            </Text>
          </Dialog.Content>
          <Dialog.Actions>
            <Button onPress={() => setConfirmClear(false)} disabled={clearing} textColor={C.muted} labelStyle={s.btnLabel}>Anuluj</Button>
            <Button onPress={clearLogs} loading={clearing} disabled={clearing} textColor={C.ink} labelStyle={s.btnLabel}>Wyczyść</Button>
          </Dialog.Actions>
        </Dialog>
      </Portal>
    </View>
  );
}

// ---- login -----------------------------------------------------------------

function Login({ note, onSubmit }) {
  const [mode, setMode] = useState('login');
  const [f, setF] = useState({ username: '', password: '' });
  const [show, setShow] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState(null);
  const set = (k) => (v) => setF({ ...f, [k]: v });
  const register = mode === 'register';
  const ready = f.username.trim() && f.password;
  const submit = async () => {
    if (!ready || busy) return;
    setBusy(true);
    setErr(null);
    try { await onSubmit(mode, f.username.trim(), f.password); } catch (e) { setErr(e.message); setBusy(false); }
  };
  return (
    <ScrollView contentContainerStyle={s.scroll} keyboardShouldPersistTaps="handled">
      <Brand />
      <Text variant="headlineSmall" style={{ marginTop: 8 }}>{register ? 'Załóż konto' : 'Zaloguj się'}</Text>
      <Text variant="bodyMedium" style={[s.muted, { marginTop: 4, marginBottom: 16 }]}>
        {register ? 'Wybierz nazwę użytkownika i hasło.' : 'Zaloguj się, aby zobaczyć swoje ule.'}
      </Text>
      {note && !err && <Notice tone="muted" icon="information-outline" text={note} />}
      <Surface style={[s.panel, note && !err && { marginTop: 12 }]} elevation={0}>
        <Input
          label="Nazwa użytkownika"
          value={f.username}
          onChangeText={set('username')}
          autoCapitalize="none"
          autoCorrect={false}
          autoComplete="username"
          textContentType="username"
          hint={register ? '3–32 znaki: litery, cyfry, . _ -' : null}
        />
        <Input
          label="Hasło"
          value={f.password}
          onChangeText={set('password')}
          secureTextEntry={!show}
          autoCapitalize="none"
          autoCorrect={false}
          autoComplete={register ? 'new-password' : 'current-password'}
          textContentType={register ? 'newPassword' : 'password'}
          right={<TextInput.Icon icon={show ? 'eye-off' : 'eye'} onPress={() => setShow(!show)} forceTextInputFocus={false} />}
          onSubmitEditing={submit}
          hint={register ? 'Co najmniej 6 znaków.' : null}
          style={{ marginTop: 16 }}
        />
      </Surface>
      {err && <Notice text={err} />}
      <PrimaryButton onPress={submit} loading={busy} disabled={busy || !ready} style={{ marginTop: 20 }}>
        {register ? 'Załóż konto' : 'Zaloguj się'}
      </PrimaryButton>
      <Button
        onPress={() => { setMode(register ? 'login' : 'register'); setErr(null); }}
        textColor={C.honeyDark}
        style={{ marginTop: 4 }}
        labelStyle={s.btnLabel}
      >
        {register ? 'Mam już konto, zaloguj się' : 'Nie masz konta? Załóż je'}
      </Button>
    </ScrollView>
  );
}

// ---- root ------------------------------------------------------------------

/** Logged-in part of the app. */
function Main({ me, onLogout }) {
  const [hives, setHives] = useState(null);
  const [error, setError] = useState(null);
  const [refreshing, setRefreshing] = useState(false);
  const [screen, setScreen] = useState({ name: 'list' });

  const load = useCallback(async () => {
    try {
      setHives(await api.listHives());
      setError(null);
    } catch (e) {
      setError(e.message);
    }
  }, []);

  const refresh = useCallback(async () => {
    setRefreshing(true);
    await load();
    setRefreshing(false);
  }, [load]);

  useEffect(() => {
    load();
    const t = setInterval(load, POLL_MS);
    return () => clearInterval(t);
  }, [load]);

  const home = () => setScreen({ name: 'list' });
  // Reload even on failure, so the screen always matches the server (e.g. the alarm already ended).
  const dismiss = async (id) => { try { await api.dismiss(id); } finally { await load(); } };

  let body;
  if (screen.name === 'add') {
    body = <AddHive onCancel={home} onSave={async (h) => { await api.createHive(h); await load(); home(); }} />;
  } else if (screen.name === 'details') {
    const hive = (hives || []).find((h) => h.id === screen.id);
    body = hive ? (
      <Details
        key={hive.id}
        hive={hive}
        onDismiss={dismiss}
        onBack={home}
        onSave={async (u) => { await api.updateHive(hive.id, u); await load(); home(); }}
      />
    ) : (
      <View style={{ flex: 1 }}>
        <TopBar title="VespaGuard" onBack={home} />
        <View style={s.scroll}><Notice tone="muted" text="Nie znaleziono ula." /></View>
      </View>
    );
  } else {
    body = (
      <List
        hives={hives}
        me={me}
        onDismiss={dismiss}
        error={error}
        refreshing={refreshing}
        onRefresh={refresh}
        onOpen={(id) => setScreen({ name: 'details', id })}
        onAdd={() => setScreen({ name: 'add' })}
        onLogout={onLogout}
      />
    );
  }
  return body;
}

function Root() {
  const insets = useSafeAreaInsets();
  const [auth, setAuth] = useState(undefined); // undefined = still reading the saved login, null = logged out
  const [note, setNote] = useState(null);

  useEffect(() => {
    session.onExpired(() => {
      session.clear();
      setNote('Sesja wygasła. Zaloguj się ponownie.');
      setAuth(null);
    });
    session.load().then(setAuth);
  }, []);

  const signIn = async (mode, username, password) => {
    const res = await (mode === 'register' ? api.register : api.login)(username, password);
    await session.save(res);
    setNote(null);
    setAuth(res);
  };

  const signOut = () => {
    api.logout().catch(() => {}); // sends the current token before it's forgotten below
    session.clear();
    setAuth(null);
  };

  let body = null;
  if (auth === null) body = <Login note={note} onSubmit={signIn} />;
  else if (auth) body = <Main key={auth.user.id} me={auth.user} onLogout={signOut} />;

  return (
    <View style={[s.root, { paddingTop: insets.top }]}>
      <StatusBar style="dark" />
      <View style={s.container}>{body}</View>
    </View>
  );
}

export default function App() {
  const [loaded, fontError] = useFonts({ Inter_400Regular, Inter_600SemiBold, Inter_700Bold });
  if (!loaded && !fontError) {
    return <View style={{ flex: 1, backgroundColor: C.bg }} />;
  }
  return (
    <SafeAreaProvider>
      <PaperProvider theme={theme}>
        <Root />
      </PaperProvider>
    </SafeAreaProvider>
  );
}

// ---- styles ----------------------------------------------------------------

const box = { borderWidth: 1, borderColor: C.line, backgroundColor: C.surface };

const s = StyleSheet.create({
  root: { flex: 1, backgroundColor: C.bg },
  container: { flex: 1, width: '100%', maxWidth: 560, alignSelf: 'center' },
  scroll: { padding: 20, paddingTop: 12, paddingBottom: 120 },
  muted: { color: C.muted },
  sectionLabel: { color: C.muted, letterSpacing: 0.8, marginTop: 28, marginBottom: 10, fontSize: 12 },

  brand: { flexDirection: 'row', alignItems: 'center', gap: 14, marginTop: 8, marginBottom: 20 },
  logo: { width: 48, height: 48, borderRadius: 14, backgroundColor: C.honey, alignItems: 'center', justifyContent: 'center' },

  summary: { flexDirection: 'row', alignItems: 'center', gap: 14, padding: 16, borderRadius: 18 },
  summaryIcon: { width: 40, height: 40, borderRadius: 20, alignItems: 'center', justifyContent: 'center' },

  alertHero: { backgroundColor: C.alert, borderRadius: 24, padding: 22 },
  alertHeroIcon: { width: 56, height: 56, alignItems: 'center', justifyContent: 'center' },
  alertHalo: { position: 'absolute', width: 56, height: 56, borderRadius: 28, backgroundColor: 'rgba(255,255,255,0.3)' },
  alertKicker: { color: 'rgba(255,255,255,0.8)', letterSpacing: 1.5, marginTop: 16, fontSize: 12 },
  alertTitle: { color: '#fff', marginTop: 2 },
  alertSub: { color: 'rgba(255,255,255,0.9)', marginTop: 6 },
  alertHive: { marginTop: 16, paddingTop: 12, borderTopWidth: 1, borderTopColor: 'rgba(255,255,255,0.25)' },
  alertHiveHead: { flexDirection: 'row', alignItems: 'center', gap: 8 },


  // username under the logout button, cut short so the brand title never gets squeezed
  userBox: { alignItems: 'center', maxWidth: 76 },

  card: { ...box, borderRadius: 20 },
  cardAlert: { backgroundColor: '#FFF5F6', borderColor: C.alertLine },
  cardTouch: { borderRadius: 20 },
  cardRow: { flexDirection: 'row', alignItems: 'center', gap: 14, padding: 16 },
  avatar: { width: 52, height: 52, borderRadius: 26, alignItems: 'center', justifyContent: 'center' },

  fab: { position: 'absolute', right: 20, borderRadius: 18 },

  // zIndex 0 keeps the map's own layers under the floating button
  map: { ...box, height: 240, borderRadius: 20, overflow: 'hidden', backgroundColor: C.offBg, zIndex: 0 },

  empty: { alignItems: 'center', paddingTop: 56, paddingHorizontal: 24 },
  emptyIcon: { width: 88, height: 88, borderRadius: 44, backgroundColor: C.honeySoft, alignItems: 'center', justifyContent: 'center' },

  notice: { flexDirection: 'row', alignItems: 'center', gap: 12, padding: 14, borderRadius: 14, marginTop: 12 },

  topBar: { flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 12, paddingTop: 8, paddingBottom: 4 },

  panel: { ...box, borderRadius: 20, padding: 16 },
  input: { backgroundColor: C.surface, fontSize: 15 },
  hint: { color: C.muted, marginTop: 4, marginLeft: 4 },

  btn: { borderRadius: 14 },
  btnContent: { height: 50 },
  btnLabel: { fontFamily: 'Inter_600SemiBold', fontSize: 15, letterSpacing: 0 },

  hero: { flexDirection: 'row', alignItems: 'center', gap: 18, padding: 18, borderRadius: 22 },
  heroIcon: { width: 60, height: 60, borderRadius: 30, alignItems: 'center', justifyContent: 'center' },
  statsPanel: { ...box, flexDirection: 'row', alignItems: 'center', borderRadius: 20, marginTop: 12, paddingVertical: 14 },
  stat: { flex: 1, flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 16 },
  statDivider: { width: 1, alignSelf: 'stretch', backgroundColor: C.line },

  sectionRow: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', marginTop: 28, marginBottom: 6, minHeight: 36 },
  dialog: { backgroundColor: C.surface, borderRadius: 20, width: '88%', maxWidth: 420, alignSelf: 'center', marginHorizontal: 0 },

  logPanel: { ...box, borderRadius: 20, overflow: 'hidden' },
  logRow: { flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 16, paddingVertical: 12 },
  logDivider: { borderBottomWidth: 1, borderBottomColor: C.line },
  logIcon: { width: 28, height: 28, borderRadius: 14, alignItems: 'center', justifyContent: 'center' },
});
