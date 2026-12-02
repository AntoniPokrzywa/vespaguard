import { useEffect, useRef, useState } from 'react';
import { Animated, PanResponder, Platform, StyleSheet, View } from 'react-native';
import { ActivityIndicator, Text } from 'react-native-paper';
import { MaterialCommunityIcons as Icon } from '@expo/vector-icons';

const KNOB = 48;
const PAD = 4;
const NATIVE = Platform.OS !== 'web';
const WEB_KNOB = Platform.OS === 'web' ? { cursor: 'grab', touchAction: 'none', userSelect: 'none' } : null;

/**
 * Slide to confirm: drag the knob all the way right to call `onSwipe` (async).
 * Deliberate on purpose, so nobody claims an alarm by brushing the screen.
 * colors = { track, knob, icon, text }
 */
export default function SwipeButton({ label, onSwipe, colors }) {
  const x = useRef(new Animated.Value(0)).current;
  const [width, setWidth] = useState(0);
  const [busy, setBusy] = useState(false);
  const mounted = useRef(true);
  useEffect(() => () => { mounted.current = false; }, []);

  // The pan responder is created once, so it reads current values from here.
  const live = useRef({}).current;
  live.max = Math.max(1, width - KNOB - PAD * 2);
  live.back = () => Animated.spring(x, { toValue: 0, bounciness: 6, useNativeDriver: NATIVE }).start();
  live.fire = async () => {
    if (live.busy) return;
    live.busy = true;
    setBusy(true);
    Animated.timing(x, { toValue: live.max, duration: 120, useNativeDriver: NATIVE }).start();
    try {
      await onSwipe();
    } finally {
      live.busy = false;
      if (mounted.current) {
        setBusy(false);
        live.back();
      }
    }
  };

  const pan = useRef(
    PanResponder.create({
      onStartShouldSetPanResponder: () => !live.busy,
      onMoveShouldSetPanResponder: () => !live.busy,
      onPanResponderTerminationRequest: () => false,
      onPanResponderMove: (_, g) => x.setValue(Math.min(Math.max(0, g.dx), live.max)),
      onPanResponderRelease: (_, g) => (g.dx >= live.max * 0.85 ? live.fire() : live.back()),
      onPanResponderTerminate: () => live.back(),
    }),
  ).current;

  const labelOpacity = x.interpolate({ inputRange: [0, live.max * 0.6], outputRange: [1, 0], extrapolate: 'clamp' });

  return (
    <View
      style={[st.track, { backgroundColor: colors.track }]}
      onLayout={(e) => setWidth(e.nativeEvent.layout.width)}
      accessible
      accessibilityRole="button"
      accessibilityLabel={label}
      accessibilityActions={[{ name: 'activate' }]}
      onAccessibilityAction={() => live.fire()}
    >
      <Animated.View pointerEvents="none" style={[st.label, { opacity: labelOpacity }]}>
        <Text variant="labelLarge" numberOfLines={1} style={{ color: colors.text }}>{label}</Text>
      </Animated.View>
      <Animated.View
        {...pan.panHandlers}
        style={[st.knob, WEB_KNOB, { backgroundColor: colors.knob, transform: [{ translateX: x }] }]}
      >
        {busy ? <ActivityIndicator size={20} color={colors.icon} /> : <Icon name="chevron-double-right" size={26} color={colors.icon} />}
      </Animated.View>
    </View>
  );
}

const st = StyleSheet.create({
  track: { height: KNOB + PAD * 2, borderRadius: (KNOB + PAD * 2) / 2, padding: PAD, justifyContent: 'center' },
  label: { ...StyleSheet.absoluteFillObject, alignItems: 'center', justifyContent: 'center', paddingLeft: KNOB + PAD * 2, paddingRight: 16 },
  knob: { width: KNOB, height: KNOB, borderRadius: KNOB / 2, alignItems: 'center', justifyContent: 'center' },
});
