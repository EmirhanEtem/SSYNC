import React, { useState, useEffect, useRef, useCallback, memo } from 'react';
import {
  View,
  Text,
  StyleSheet,
  TouchableOpacity,
  NativeModules,
  StatusBar,
  Animated,
  FlatList,
  Dimensions,
  Alert,
} from 'react-native';

const { AudioModule } = NativeModules;
const { width: SW } = Dimensions.get('window');
const POLL_MS = 300;
const THROTTLE_MS = 50;

const CAT_COLORS: Record<string, string> = {
  voice: '#00E5FF', music: '#E040FB', urban: '#FF6D00', nature: '#76FF03',
};
const CAT_ICONS: Record<string, string> = {
  voice: '🎙️', music: '🎵', urban: '🏙️', nature: '🌿',
};

interface Discovery {
  id: number;
  label: string;
  category: string;
  stemIndex: number;
  confidence: number;
  energyDb: number;
  gain: number;
  active: boolean;
  ageSec: number;
}

function useThrottle<T extends (...args: any[]) => void>(fn: T, ms: number): T {
  const lastCall = useRef(0);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  return useCallback((...args: any[]) => {
    const now = Date.now();
    if (now - lastCall.current >= ms) {
      lastCall.current = now;
      fn(...args);
    } else if (!timer.current) {
      timer.current = setTimeout(() => {
        lastCall.current = Date.now();
        fn(...args);
        timer.current = null;
      }, ms - (now - lastCall.current));
    }
  }, [fn, ms]) as T;
}

const DiscoverySlider = memo(function DiscoverySlider({
  item, onGainChange,
}: {
  item: Discovery;
  onGainChange: (id: number, gain: number) => void;
}) {
  const fadeAnim = useRef(new Animated.Value(0)).current;
  const slideAnim = useRef(new Animated.Value(40)).current;
  const pulseAnim = useRef(new Animated.Value(0.3)).current;
  const mounted = useRef(false);

  useEffect(() => {
    if (!mounted.current) {
      mounted.current = true;
      Animated.parallel([
        Animated.timing(fadeAnim, { toValue: 1, duration: 500, useNativeDriver: true }),
        Animated.spring(slideAnim, { toValue: 0, friction: 8, useNativeDriver: true }),
      ]).start();
    }
  }, []);

  useEffect(() => {
    if (item.active) {
      Animated.loop(Animated.sequence([
        Animated.timing(pulseAnim, { toValue: 1, duration: 500, useNativeDriver: true }),
        Animated.timing(pulseAnim, { toValue: 0.3, duration: 500, useNativeDriver: true }),
      ])).start();
    } else {
      Animated.timing(pulseAnim, { toValue: 0.15, duration: 400, useNativeDriver: true }).start();
    }
  }, [item.active]);

  const color = CAT_COLORS[item.category] || '#888';
  const icon = CAT_ICONS[item.category] || '🔊';
  const confPct = Math.round(item.confidence * 100);
  const TRACK_W = SW - 160;
  const barW = Math.max(0, Math.min(1, item.gain / 4)) * TRACK_W;

  const handleTouch = (evt: any) => {
    const x = evt.nativeEvent.locationX;
    const g = Math.max(0, Math.min(4, (x / TRACK_W) * 4));
    onGainChange(item.id, g);
  };

  return (
    <Animated.View style={[
      styles.row,
      {
        opacity: Animated.multiply(fadeAnim, item.active ? 1 : 0.45),
        transform: [{ translateY: slideAnim }],
        borderLeftColor: color,
      },
    ]}>
      <View style={styles.labelBox}>
        <View style={styles.labelTop}>
          <Animated.View style={[styles.liveDot, { backgroundColor: color, opacity: pulseAnim }]} />
          <Text style={styles.iconText}>{icon}</Text>
          <Text style={[styles.labelText, { color }]} numberOfLines={1} ellipsizeMode="tail">
            {item.label}
          </Text>
        </View>
        <Text style={styles.metaText}>
          {confPct}%{item.active ? ' ● LIVE' : ''}
        </Text>
      </View>

      <View
        style={[styles.trackOuter, { width: TRACK_W }]}
        onStartShouldSetResponder={() => true}
        onMoveShouldSetResponder={() => true}
        onResponderGrant={handleTouch}
        onResponderMove={handleTouch}>
        <View style={styles.trackGlass} />
        <Animated.View style={[styles.trackFill, {
          width: barW,
          backgroundColor: color,
          opacity: item.active ? 0.7 : 0.3,
        }]} />
        <View style={[styles.knob, { left: Math.max(0, barW - 10), backgroundColor: color }]}>
          <View style={[styles.knobInner, { backgroundColor: color }]} />
        </View>
      </View>
    </Animated.View>
  );
});

export default function App() {
  const [running, setRunning] = useState(false);
  const [initing, setIniting] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [discoveries, setDiscoveries] = useState<Discovery[]>([]);
  const [inputDb, setInputDb] = useState(-96);
  const pollRef = useRef<ReturnType<typeof setInterval> | null>(null);
  const pulseAnim = useRef(new Animated.Value(0.2)).current;

  useEffect(() => {
    if (running) {
      Animated.loop(Animated.sequence([
        Animated.timing(pulseAnim, { toValue: 1, duration: 700, useNativeDriver: true }),
        Animated.timing(pulseAnim, { toValue: 0.2, duration: 700, useNativeDriver: true }),
      ])).start();
    } else {
      pulseAnim.setValue(0);
    }
  }, [running]);

  useEffect(() => {
    setIniting(true);
    AudioModule?.init('auramix_model.tflite')
      .then(() => { setIniting(false); setError(null); })
      .catch((e: any) => { setIniting(false); setError(e.message); });
    return () => { AudioModule?.shutdown(); };
  }, []);

  useEffect(() => {
    if (!running) {
      if (pollRef.current) clearInterval(pollRef.current);
      return;
    }
    pollRef.current = setInterval(async () => {
      try {
        const [json, level] = await Promise.all([
          AudioModule.getDiscoveredSounds(),
          AudioModule.getInputLevel(),
        ]);
        const parsed: Discovery[] = JSON.parse(json || '[]');
        const seen = new Set<string>();
        const deduped = parsed.filter(d => {
          if (seen.has(d.label)) return false;
          seen.add(d.label);
          return true;
        });
        setDiscoveries(deduped);
        setInputDb(typeof level === 'number' ? level : -96);
      } catch { /* silent */ }
    }, POLL_MS);
    return () => { if (pollRef.current) clearInterval(pollRef.current); };
  }, [running]);

  const rawGainChange = useCallback((id: number, gain: number) => {
    AudioModule?.setDiscoveryGain(id, gain);
    setDiscoveries(prev => prev.map(d => d.id === id ? { ...d, gain } : d));
  }, []);
  const handleGainChange = useThrottle(rawGainChange, THROTTLE_MS);

  const toggle = async () => {
    if (running) {
      AudioModule?.stop();
      setRunning(false);
      setDiscoveries([]);
    } else {
      try {
        await AudioModule?.start();
        setRunning(true);
        setError(null);
      } catch (e: any) {
        setError(e.message);
        if (e.code === 'PERMISSION_NEEDED')
          Alert.alert('Permission', 'Grant microphone access and try again.');
      }
    }
  };

  const activeN = discoveries.filter(d => d.active).length;
  const dbTxt = inputDb > -90 ? `${inputDb.toFixed(0)}dB` : '—';
  const cats = [...new Set(discoveries.map(d => d.category))];

  // Mic signal strength bar (0-1 scale, mapped from -60 to 0 dB)
  const micSignal = Math.max(0, Math.min(1, (inputDb + 60) / 60));

  return (
    <View style={styles.root}>
      <StatusBar barStyle="light-content" backgroundColor="#050510" />

      <View style={styles.header}>
        <Text style={styles.logo}>AURAMIX</Text>
        <Text style={styles.tagline}>DISCOVERY MODE</Text>
      </View>

      <View style={styles.statusCard}>
        {running ? (
          <View style={styles.statusRow}>
            <Animated.View style={[styles.statusDot, { opacity: pulseAnim }]} />
            <Text style={styles.statusLive}>LISTENING</Text>
            <View style={styles.pills}>
              <View style={styles.pill}>
                <Text style={styles.pillTxt}>{activeN} live</Text>
              </View>
              <View style={styles.pill}>
                <Text style={styles.pillTxt}>{discoveries.length} total</Text>
              </View>
            </View>
          </View>
        ) : (
          <Text style={styles.statusIdle}>
            {initing ? '⏳ Initializing engine...' : '🎧 Tap START to discover sounds'}
          </Text>
        )}
      </View>

      {error && (
        <View style={styles.errCard}>
          <Text style={styles.errTxt}>⚠ {error}</Text>
        </View>
      )}

      {running && discoveries.length === 0 && (
        <View style={styles.empty}>
          <Text style={styles.emptyIcon}>👂</Text>
          <Text style={styles.emptyTxt}>Analyzing environment...</Text>
          <Text style={styles.emptySub}>
            Speak or make sounds — detections appear in ~300ms
          </Text>
        </View>
      )}

      <FlatList
        data={discoveries}
        keyExtractor={item => item.label}
        renderItem={({ item }) => (
          <DiscoverySlider item={item} onGainChange={handleGainChange} />
        )}
        style={styles.list}
        contentContainerStyle={styles.listPad}
        showsVerticalScrollIndicator={false}
        removeClippedSubviews
      />

      {cats.length > 0 && (
        <View style={styles.legend}>
          {cats.map(c => (
            <View key={c} style={styles.legendItem}>
              <View style={[styles.legendDot, { backgroundColor: CAT_COLORS[c] || '#888' }]} />
              <Text style={[styles.legendTxt, { color: CAT_COLORS[c] || '#888' }]}>
                {c} ({discoveries.filter(d => d.category === c).length})
              </Text>
            </View>
          ))}
        </View>
      )}

      {/* ── Mic signal indicator ──────────────────── */}
      {running && (
        <View style={styles.micBar}>
          <Text style={styles.micLabel}>🎤 Listening...</Text>
          <View style={styles.micTrack}>
            <View style={[styles.micFill, {
              width: `${micSignal * 100}%`,
              backgroundColor: micSignal > 0.6 ? '#76FF03'
                : micSignal > 0.3 ? '#FFAB00' : '#FF1744',
            }]} />
          </View>
          <Text style={styles.micDb}>Top Signal: {dbTxt}</Text>
        </View>
      )}

      <TouchableOpacity
        style={[styles.btn, running && styles.btnStop]}
        onPress={toggle}
        disabled={initing}
        activeOpacity={0.7}>
        <Text style={styles.btnTxt}>
          {initing ? 'INITIALIZING...' : running ? '■  STOP' : '▶  START'}
        </Text>
      </TouchableOpacity>
    </View>
  );
}

const styles = StyleSheet.create({
  root: { flex: 1, backgroundColor: '#050510', paddingTop: 46 },
  header: { alignItems: 'center', marginBottom: 4 },
  logo: {
    fontSize: 28, fontWeight: '900', color: '#00E5FF', letterSpacing: 10,
    textShadowColor: '#00E5FF55', textShadowOffset: { width: 0, height: 0 }, textShadowRadius: 24,
  },
  tagline: { fontSize: 10, color: '#333', letterSpacing: 6, marginTop: 2 },

  statusCard: {
    marginHorizontal: 14, marginVertical: 6, padding: 12,
    backgroundColor: '#0a0a1a', borderRadius: 16, borderWidth: 1, borderColor: '#12122a',
  },
  statusRow: { flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', gap: 6 },
  statusDot: { width: 8, height: 8, borderRadius: 4, backgroundColor: '#00E5FF' },
  statusLive: { color: '#00E5FF', fontSize: 12, fontWeight: '800', letterSpacing: 3 },
  pills: { flexDirection: 'row', gap: 5, marginLeft: 'auto' },
  pill: { backgroundColor: '#12122a', paddingHorizontal: 8, paddingVertical: 3, borderRadius: 10 },
  pillTxt: { color: '#666', fontSize: 10, fontWeight: '600' },
  statusIdle: { color: '#444', fontSize: 13, textAlign: 'center' },

  errCard: {
    marginHorizontal: 14, marginVertical: 3, padding: 8,
    backgroundColor: '#150505', borderRadius: 10, borderWidth: 1, borderColor: '#FF1744',
  },
  errTxt: { color: '#FF5252', fontSize: 11, textAlign: 'center' },

  empty: { alignItems: 'center', paddingVertical: 36 },
  emptyIcon: { fontSize: 44, marginBottom: 10 },
  emptyTxt: { color: '#444', fontSize: 15, fontWeight: '600' },
  emptySub: { color: '#2a2a3a', fontSize: 11, marginTop: 4 },

  list: { flex: 1 },
  listPad: { paddingHorizontal: 14, paddingBottom: 8 },

  row: {
    flexDirection: 'row', alignItems: 'center',
    backgroundColor: '#0c0c1ecc', borderRadius: 14, marginVertical: 3,
    padding: 10, borderLeftWidth: 3, borderWidth: 1, borderColor: '#15152e',
    shadowColor: '#000', shadowOffset: { width: 0, height: 4 },
    shadowOpacity: 0.3, shadowRadius: 8, elevation: 6,
  },
  labelBox: { width: 100, marginRight: 10 },
  labelTop: { flexDirection: 'row', alignItems: 'center', gap: 3 },
  liveDot: { width: 5, height: 5, borderRadius: 2.5 },
  iconText: { fontSize: 13 },
  labelText: { fontSize: 12, fontWeight: '700', flex: 1 },
  metaText: { fontSize: 9, color: '#444', marginTop: 2, marginLeft: 8 },

  trackOuter: {
    height: 30, borderRadius: 15, overflow: 'hidden',
    justifyContent: 'center', backgroundColor: '#08081a',
    borderWidth: 1, borderColor: '#15152e',
  },
  trackGlass: {
    ...StyleSheet.absoluteFillObject, backgroundColor: '#ffffff06', borderRadius: 15,
  },
  trackFill: {
    position: 'absolute', left: 0, top: 0, bottom: 0, borderRadius: 15,
  },
  knob: {
    position: 'absolute', width: 20, height: 20, borderRadius: 10, top: 5,
    justifyContent: 'center', alignItems: 'center',
    shadowColor: '#000', shadowOffset: { width: 0, height: 2 },
    shadowOpacity: 0.6, shadowRadius: 4, elevation: 6,
  },
  knobInner: { width: 8, height: 8, borderRadius: 4, opacity: 0.6 },

  legend: { flexDirection: 'row', justifyContent: 'center', paddingVertical: 5, gap: 12 },
  legendItem: { flexDirection: 'row', alignItems: 'center' },
  legendDot: { width: 6, height: 6, borderRadius: 3, marginRight: 4 },
  legendTxt: { fontSize: 9, fontWeight: '700', textTransform: 'uppercase', letterSpacing: 1 },

  // ── Mic signal bar ─────────────────────
  micBar: {
    flexDirection: 'row', alignItems: 'center',
    marginHorizontal: 14, marginVertical: 4,
    paddingVertical: 6, paddingHorizontal: 12,
    backgroundColor: '#0a0a1a', borderRadius: 10,
    borderWidth: 1, borderColor: '#12122a',
    gap: 8,
  },
  micLabel: { color: '#555', fontSize: 10, fontWeight: '600', width: 70 },
  micTrack: {
    flex: 1, height: 6, backgroundColor: '#111125', borderRadius: 3, overflow: 'hidden',
  },
  micFill: { height: '100%', borderRadius: 3 },
  micDb: { color: '#666', fontSize: 10, fontWeight: '700', width: 90, textAlign: 'right' },

  btn: {
    marginHorizontal: 20, marginBottom: 32, paddingVertical: 15,
    borderRadius: 26, backgroundColor: '#0a0a1a',
    borderWidth: 2, borderColor: '#00E5FF', alignItems: 'center',
    shadowColor: '#00E5FF', shadowOffset: { width: 0, height: 0 },
    shadowOpacity: 0.35, shadowRadius: 20, elevation: 10,
  },
  btnStop: { borderColor: '#FF1744', shadowColor: '#FF1744' },
  btnTxt: { color: '#fff', fontSize: 15, fontWeight: '900', letterSpacing: 5 },
});
