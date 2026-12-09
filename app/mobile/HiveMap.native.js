// Phone map of the hives (Apple Maps on iOS, Google Maps on Android). The web uses HiveMap.web.js.
import { useEffect, useRef } from 'react';
import { StyleSheet, View } from 'react-native';
import MapView, { Marker } from 'react-native-maps';
import { STATUS, coordsOf, statusOf } from './theme';

const PAD = { top: 48, right: 48, bottom: 48, left: 48 };

/** Hives with coordinates as pins coloured by status; tap a pin, then its bubble, to open the hive. */
export default function HiveMap({ hives, onOpen, style }) {
  const ref = useRef(null);
  const located = hives.map((h) => ({ h, c: coordsOf(h) })).filter((x) => x.c);
  const coords = located.map(({ c }) => ({ latitude: c.lat, longitude: c.lng }));
  const key = coords.map((c) => `${c.latitude},${c.longitude}`).sort().join('|');

  // Frame all hives when the map is ready and whenever a hive is added/moved.
  const fit = () => {
    if (!ref.current || !coords.length) return;
    if (coords.length === 1) ref.current.animateToRegion({ ...coords[0], latitudeDelta: 0.01, longitudeDelta: 0.01 }, 0);
    else ref.current.fitToCoordinates(coords, { edgePadding: PAD, animated: false });
  };
  useEffect(fit, [key]); // eslint-disable-line react-hooks/exhaustive-deps

  return (
    <View style={style}>
      <MapView
        ref={ref}
        style={StyleSheet.absoluteFill}
        onMapReady={fit}
        initialRegion={coords[0] && { ...coords[0], latitudeDelta: 0.05, longitudeDelta: 0.05 }}
        rotateEnabled={false}
        pitchEnabled={false}
        toolbarEnabled={false}
      >
        {located.map(({ h, c }) => {
          const st = STATUS[statusOf(h)];
          return (
            <Marker
              key={h.id}
              coordinate={{ latitude: c.lat, longitude: c.lng }}
              title={h.name || h.id}
              description={st.label}
              pinColor={st.fg}
              onCalloutPress={() => onOpen(h.id)}
            />
          );
        })}
      </MapView>
    </View>
  );
}
