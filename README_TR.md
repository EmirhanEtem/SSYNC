<div align="center">

# 🎧 SSYNC — Ses Artırılmış Gerçeklik

**Telefonunuzda yapay zeka destekli, gerçek zamanlı ses keşfi ve miksaj**

[![React Native](https://img.shields.io/badge/React%20Native-0.84-61dafb?logo=react)](https://reactnative.dev/)
[![Android](https://img.shields.io/badge/Android-12%2B-3DDC84?logo=android)](https://developer.android.com/)
[![C++](https://img.shields.io/badge/C%2B%2B-17-blue?logo=cplusplus)](https://isocpp.org/)
[![TFLite](https://img.shields.io/badge/TFLite-ML-FF6F00?logo=tensorflow)](https://www.tensorflow.org/lite)
[![Lisans](https://img.shields.io/badge/Lisans-MIT-green)](LICENSE)

---

*SSYNC, telefonunuzun mikrofonu aracılığıyla çevredeki sesleri dinler, spektral yapay zeka analizi kullanarak hangi seslerin varolduğunu tespit eder ve her ses kategorisinin sesini gerçek zamanlı olarak kontrol etmenizi sağlar — gerçeklik için bir DJ mikseri gibi.*

[🇬🇧 English README](README.md)

</div>

---

## 🌟 Özellikler

### 🔍 Keşif Modu
- **Sabit kodlanmış kategoriler yok** — yapay zeka sesleri dinamik olarak keşfeder
- Gerçek zamanlı spektral analiz şunları tanımlayabilir: Konuşma, Şarkı Söyleme, Müzik, Trafik, Kuş Sesi, Rüzgar, Motor Sesi ve daha fazlası
- Ses tespit edildiğinde yeni slider'lar otomatik olarak belirir
- 8 saniye sessizlikten sonra slider'lar kaybolur

### 🎛️ Gerçek Zamanlı Mikser
- Her keşfedilen ses için ayrı ses kontrolü
- Dokunarak ayarlanabilen yatay slider'lar
- Glassmorphism koyu tema + neon renk kodlaması:
  - 🎙️ **Cyan** — Ses (Konuşma, Fısıltı)
  - 🎵 **Mor** — Müzik (Klavye, Şarkı)
  - 🏙️ **Turuncu** — Şehir (Trafik, Motor, Darbe)
  - 🌿 **Yeşil** — Doğa (Kuş Sesi, Rüzgar)

### ⚡ Ultra-Düşük Gecikme
- **Oboe** ses motoru: `Exclusive` + `LowLatency` mod
- Maksimum AI doğruluğu için 48kHz telefon mikrofonu
- C++ DSP pipeline — sıfır bellek ayırma, kilit-bağımsız ses işleme
- ~64ms sınıflandırma aralığı, 300ms kontrol penceresi

### 🧠 Yapay Zeka Pipeline'ı
- **Kaynak Ayrıştırma** (4 stem TFLite modeli) — Ses, Müzik, Trafik, Doğa ayrıştırma
- **Spektral Sınıflandırıcı** — ZCR, spektral ağırlık merkezi, yüksek frekans oranı analizi
- **Konsensüs Oylaması** — 4 çerçeve penceresi, yanlış tespitleri önlemek için %50 eşik
- **5x Dijital Ön-Yükseltme** — artırılmış mikrofon hassasiyeti

---

## 🏗️ Mimari

```
┌─────────────┐     ┌──────────────────────────────────────┐
│ Telefon Mic │────▶│  Oboe (48kHz, Exclusive, LowLatency) │
│  (Dahili)   │     └──────────────┬───────────────────────┘
└─────────────┘                    │
                                   ▼
                    ┌──────────────────────────┐
                    │     AudioEngine (C++)     │
                    │                          │
                    │  ┌─ 5x Ön-Yükseltme ─┐   │
                    │  │ processBlock()    │   │
                    │  └──────┬────────────┘   │
                    │         │                │
                    │  ┌──────▼────────────┐   │
                    │  │ Kaynak Ayrıştırma │   │
                    │  │ (TFLite 4-stem)   │   │
                    │  └──────┬────────────┘   │
                    │         │                │
                    │  ┌──────▼────────────┐   │
                    │  │ Spektral Özellik  │   │
                    │  │ ZCR + Ağr.Merkezi │   │
                    │  └──────┬────────────┘   │
                    │         │                │
                    │  ┌──────▼────────────┐   │
                    │  │ Sezgisel Sınıflama│   │
                    │  │ + Oylama Penceresi│   │
                    │  └──────┬────────────┘   │
                    │         │                │
                    │  ┌──────▼────────────┐   │
                    │  │ Keşif Haritası    │   │
                    │  │ (mutex korumalı)  │   │
                    │  └───────────────────┘   │
                    └────────────┬──────────────┘
                                 │ JNI Köprüsü
                    ┌────────────▼──────────────┐
                    │   AudioModule (Java)       │
                    │   React Native Köprüsü     │
                    └────────────┬──────────────┘
                                 │ JSON
                    ┌────────────▼──────────────┐
                    │   App.tsx (React Native)   │
                    │   Dinamik FlatList Arayüz  │
                    │   Glassmorphism + Neon     │
                    └───────────────────────────┘
```

---

## 📁 Proje Yapısı

```
SSYNC/
├── App.tsx                          # React Native arayüzü (Keşif Modu)
├── index.js                         # Başlangıç noktası
├── package.json
├── android/
│   ├── app/
│   │   ├── build.gradle
│   │   └── src/main/
│   │       ├── AndroidManifest.xml
│   │       ├── assets/
│   │       │   └── auramix_model.tflite    # ML modeli
│   │       ├── java/com/auramixapp/
│   │       │   ├── AudioModule.java        # JNI ↔ React köprüsü
│   │       │   ├── AudioPackage.java       # RN paket kaydı
│   │       │   ├── MainActivity.kt
│   │       │   └── MainApplication.kt
│   │       ├── cpp/                        # C++ Ses Motoru
│   │       │   ├── AudioEngine.h           # Motor başlık dosyası
│   │       │   ├── AudioEngine.cpp         # DSP + AI sınıflandırıcı
│   │       │   ├── AudioBridge.cpp         # JNI köprüsü
│   │       │   ├── OboeAudioStream.h       # Oboe başlık dosyası
│   │       │   └── OboeAudioStream.cpp     # Düşük gecikmeli ses I/O
│   │       └── jni/
│   │           ├── CMakeLists.txt          # Build yapılandırması
│   │           └── OnLoad.cpp
│   └── gradle.properties
└── ml/
    └── train_and_export.py                 # TFLite model eğitimi
```

---

## 🚀 Başlangıç

### Ön Gereksinimler

- **Node.js** 18+
- **Java JDK** 17
- **Android SDK** (API 33+)
- **Android NDK** (C++ derleme için)
- **Python 3.10+** (sadece model eğitimi için)
- USB hata ayıklama etkin bir **Android telefon**

### Kurulum

```bash
# 1. Repoyu klonlayın
git clone https://github.com/EmirhanEtem/SSYNC.git
cd SSYNC

# 2. Node bağımlılıklarını yükleyin
npm install

# 3. Cihaza derleyip çalıştırın
npx react-native run-android
```

### Bağımsız APK Oluşturma

```bash
# JavaScript'i APK'nın içine gömün
npx react-native bundle \
  --platform android --dev false \
  --entry-file index.js \
  --bundle-output android/app/src/main/assets/index.android.bundle \
  --assets-dest android/app/src/main/res/

# Release APK oluşturun
cd android && ./gradlew assembleRelease

# Çıktı: android/app/build/outputs/apk/release/app-release.apk
```

### ML Modelini Eğitme (İsteğe Bağlı)

```bash
cd ml
pip install tensorflow numpy
python train_and_export.py
# Çıktı: auramix_model.tflite → android/app/src/main/assets/ dizinine kopyalayın
```

---

## 🔧 Yapılandırma

### Ses Motoru Sabitleri (`AudioEngine.h`)

| Sabit | Varsayılan | Açıklama |
|-------|-----------|----------|
| `kSampleRate` | 48000 | Mikrofon örnekleme hızı (Hz) |
| `kInputPreAmp` | 5.0 | Dijital giriş kazanç çarpanı |
| `kClassifyEveryN` | 8 | Her N ses geri çağrısında sınıflandır |
| `kVotingWindowSize` | 4 | Konsensüs oylaması için çerçeve sayısı |
| `kConsensusThreshold` | 0.50 | Tespit onayı için min oy oranı |
| `kConfidenceThreshold` | 0.35 | Tek tespit için min güven skoru |
| `kCooldownMs` | 8000 | İnaktif slider kaldırma süresi (ms) |

### Hata Ayıklama Logları

```bash
# Logcat'te gerçek zamanlı AI tespitlerini görüntüleyin
adb logcat -s AuraMixAI

# Örnek çıktı:
# AuraMixAI: Detected [Speech: 0.90, Voice: 0.70] | inputDb=-15.2 zcr=0.230
# AuraMixAI: NEW DISCOVERY: [Speech] category=voice confidence=100% votes=4/4
```

---

## 🛠️ Teknoloji Yığını

| Katman | Teknoloji |
|--------|-----------|
| **Ön Yüz** | React Native 0.84 (Yeni Mimari) |
| **Köprü** | JNI (Java ↔ C++) + NativeModules (JS ↔ Java) |
| **Ses G/Ç** | Google Oboe (AAudio/OpenSL ES) |
| **DSP Motoru** | Custom C++17, kilit-bağımsız işleme |
| **ML Çıkarım** | TensorFlow Lite C API |
| **Sınıflandırma** | Spektral sezgisel analiz (ZCR, Centroid, HFR) |
| **Build Sistemi** | Gradle + CMake + Metro |

---

## 🤝 Katkıda Bulunma

Katkılarınızı bekliyoruz! Lütfen bir Pull Request göndermekten çekinmeyin.

1. Repoyu fork edin
2. Feature branch'i oluşturun (`git checkout -b feature/harika-ozellik`)
3. Değişikliklerinizi commit edin (`git commit -m 'Harika özellik ekle'`)
4. Branch'e push edin (`git push origin feature/harika-ozellik`)
5. Pull Request açın

---

## 📄 Lisans

Bu proje MIT Lisansı altında lisanslanmıştır — ayrıntılar için [LICENSE](LICENSE) dosyasına bakın.

---

## 👤 Geliştirici

**Emirhan Etem**
- GitHub: [@EmirhanEtem](https://github.com/EmirhanEtem)

---

<div align="center">
  <sub>Gerçek zamanlı ses için C++ ve ❤️ ile yapıldı</sub>
</div>
