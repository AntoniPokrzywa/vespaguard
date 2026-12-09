// Web map of the hives: Leaflet + OpenStreetMap tiles (no API key). Native uses HiveMap.native.js.
import { useEffect, useRef } from 'react';
import { View } from 'react-native';
import L from 'leaflet';
import 'leaflet/dist/leaflet.css';
import { C, STATUS, coordsOf, statusOf } from './theme';

const CSS = `
.vg-map.leaflet-container { font-family: Inter_400Regular, system-ui, sans-serif; background: ${C.offBg}; }
.vg-pin { width: 22px; height: 22px; margin: 3px; box-sizing: border-box; border-radius: 50%;
  border: 3px solid #fff; box-shadow: 0 1px 4px rgba(0,0,0,.35); position: relative; cursor: pointer; }
.vg-pin-alert::after { content: ''; position: absolute; inset: -9px; border-radius: 50%;
  border: 3px solid ${C.alert}; animation: vg-ring 1.4s ease-out infinite; }
@keyframes vg-ring { from { transform: scale(.5); opacity: 1; } to { transform: scale(1.3); opacity: 0; } }
.leaflet-tooltip.vg-label { font-family: Inter_600SemiBold, system-ui, sans-serif; font-size: 12px; color: ${C.ink};
  padding: 2px 8px; border: 0; border-radius: 8px; box-shadow: 0 1px 4px rgba(0,0,0,.2); }
.leaflet-tooltip.vg-label::before { display: none; }
`;
if (typeof document !== 'undefined' && !document.getElementById('vg-map-css')) {
  const tag = document.createElement('style');
  tag.id = 'vg-map-css';
  tag.textContent = CSS;
  document.head.appendChild(tag);
}

const esc = (s) => String(s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
const pin = (status) =>
  L.divIcon({
    className: '', // no default white box
    iconSize: [28, 28],
    iconAnchor: [14, 14],
    html: `<div class="vg-pin vg-pin-${status}" style="background:${STATUS[status].fg}"></div>`,
  });

/** Hives with coordinates as pins coloured by status; click a pin to open the hive. */
export default function HiveMap({ hives, onOpen, style }) {
  const el = useRef(null);
  const map = useRef(null);
  const pins = useRef(new Map()); // hive id -> marker
  const fitted = useRef('');
  const open = useRef(onOpen);
  open.current = onOpen;

  useEffect(() => {
    const m = L.map(el.current, {
      scrollWheelZoom: false, // the page scrolls over the map; zoom with +/- or pinch
      dragging: !L.Browser.mobile, // phones: one finger scrolls the page, two fingers move/zoom the map
    });
    L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
      maxZoom: 19,
      attribution: '&copy; <a href="https://www.openstreetmap.org/copyright" target="_blank" rel="noreferrer">OpenStreetMap</a>',
    }).addTo(m);
    m.attributionControl.setPrefix(false);
    el.current.classList.add('vg-map');
    map.current = m;
    const resize = new ResizeObserver(() => m.invalidateSize());
    resize.observe(el.current);
    return () => {
      resize.disconnect();
      m.remove();
      map.current = null;
      pins.current.clear();
      fitted.current = '';
    };
  }, []);

  useEffect(() => {
    const m = map.current;
    const located = hives.map((h) => ({ h, c: coordsOf(h) })).filter((x) => x.c);
    const seen = new Set();
    for (const { h, c } of located) {
      seen.add(h.id);
      const status = statusOf(h);
      const name = esc(h.name || h.id);
      let mk = pins.current.get(h.id);
      if (!mk) {
        mk = L.marker([c.lat, c.lng], { icon: pin(status), keyboard: true, title: h.name || h.id })
          .bindTooltip(name, { permanent: true, direction: 'top', offset: [0, -14], className: 'vg-label' })
          .on('click', () => open.current(h.id))
          .addTo(m);
        mk.vgStatus = status;
        pins.current.set(h.id, mk);
      } else {
        mk.setLatLng([c.lat, c.lng]).setTooltipContent(name);
        if (mk.vgStatus !== status) {
          mk.setIcon(pin(status));
          mk.vgStatus = status;
        }
      }
      mk.setZIndexOffset(status === 'alert' ? 1000 : 0);
    }
    for (const [id, mk] of pins.current) {
      if (!seen.has(id)) {
        mk.remove();
        pins.current.delete(id);
      }
    }
    // Frame all hives on first load and whenever a hive is added/moved, not on every refresh.
    const key = located.map(({ c }) => `${c.lat},${c.lng}`).sort().join('|');
    if (key && key !== fitted.current) {
      fitted.current = key;
      const pts = located.map(({ c }) => [c.lat, c.lng]);
      if (pts.length === 1) m.setView(pts[0], 15);
      else m.fitBounds(pts, { padding: [40, 40], maxZoom: 16 });
    }
  }, [hives]);

  return (
    <View style={style}>
      <div ref={el} style={{ position: 'absolute', top: 0, right: 0, bottom: 0, left: 0 }} />
    </View>
  );
}
