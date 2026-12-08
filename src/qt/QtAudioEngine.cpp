#include "QtAudioEngine.h"
#include <QAudioDevice>
#include <QAudioSink>
#include <QMediaDevices>
#include <QMutexLocker>
#include <algorithm>
#include <cmath>
#include <cstring>
namespace {
/** Sample rate of the firmware engine's PCM (prg32::FirmwareAudio::SampleRate). */
constexpr double FirmwarePcmRate = 22050.0;
} // namespace
QtAudioEngine::QtAudioEngine(QObject* p) : QIODevice(p) {
    channelVolumes_.fill(1.f);
    channelPans_.fill(0.f);
    open(QIODevice::ReadOnly);
}
QtAudioEngine::~QtAudioEngine() {
    shutdown();
}
void QtAudioEngine::ensureStarted() {
    if (sink_ && sink_->state() != QAudio::StoppedState)
        return;
    auto dev = QMediaDevices::defaultAudioOutput();
    QAudioFormat f;
    f.setSampleRate(44100);
    f.setChannelCount(2);
    f.setSampleFormat(QAudioFormat::Float);
    if (!dev.isFormatSupported(f))
        f = dev.preferredFormat();
    format_ = f;
    sink_ = std::make_unique<QAudioSink>(dev, format_);
    // Qt fills the device's buffer from this (the GUI) thread, which a heavy cartridge frame holds for up to
    // 49 ms (Pompeii on an iPhone 12). A 250 ms buffer rides out such a frame where 2048 frames (43 ms at
    // 48 kHz) ran dry and the device played silence.
    constexpr qint64 DeviceBufferMicroseconds = 250000;
    sink_->setBufferSize(std::max(4096, format_.bytesForDuration(DeviceBufferMicroseconds)));
    sink_->start(this);
}
void QtAudioEngine::configure(int) {
    ensureStarted();
}
void QtAudioEngine::shutdown() {
    stopAll();
    if (sink_) {
        sink_->stop();
        sink_.reset();
    }
}
void QtAudioEngine::tone(double hz, int ms, uint8_t volume) {
    int rate = 44100, count = std::max(1, rate * std::max(1, ms) / 1000);
    std::vector<float> s(count);
    for (int n = 0; n < count; n++) {
        double ph = double(n) * hz / rate;
        s[n] = float(std::sin(ph * 2 * 3.14159265358979323846));
    }
    playPCM(0, s, rate, 1, volume, 0, -1, -1);
}
void QtAudioEngine::noteOn(int ch, int note, uint8_t vel, int8_t pan) {
    ensureStarted();
    Voice v;
    v.kind = Kind::Oscillator;
    v.channel = ch & 7;
    v.frequency = 440.0 * std::pow(2.0, double(note - 69) / 12.0);
    v.volume = float(vel) / 255.f;
    v.pan = float(pan) / 64.f;
    QMutexLocker l(&mutex_);
    std::erase_if(voices_, [&](auto& x) { return x.channel == v.channel; });
    voices_.push_back(std::move(v));
}
void QtAudioEngine::synthNoteOn(
    int ch, int note, uint8_t vel, int8_t pan, prg32::SynthParameters parameters) {
    ensureStarted();
    Voice voice;
    voice.kind = Kind::Synth;
    voice.channel = ch & 7;
    voice.frequency = 440.0 * std::pow(2.0, double(note - 69) / 12.0);
    voice.volume = float(vel) / 255.f;
    voice.pan = float(pan) / 64.f;
    voice.synth = parameters;
    QMutexLocker lock(&mutex_);
    std::erase_if(voices_, [&](auto& existing) { return existing.channel == voice.channel; });
    voices_.push_back(std::move(voice));
}
void QtAudioEngine::noteOff(int ch) {
    stop(ch);
}
void QtAudioEngine::playPCM(int ch,
                            const std::vector<float>& s,
                            double sourceRate,
                            double pitch,
                            uint8_t vol,
                            int8_t pan,
                            int ls,
                            int le) {
    if (s.empty())
        return;
    ensureStarted();
    Voice v;
    v.kind = Kind::Pcm;
    v.channel = ch & 7;
    v.samples = s;
    v.increment = std::max(.01, sourceRate / double(std::max(1, format_.sampleRate())) * pitch);
    v.volume = float(vol) / 255.f;
    v.pan = float(pan) / 64.f;
    v.loopStart = ls;
    v.loopEnd = le;
    QMutexLocker l(&mutex_);
    std::erase_if(voices_, [&](auto& x) { return x.channel == v.channel; });
    voices_.push_back(std::move(v));
}
void QtAudioEngine::stop(int ch) {
    QMutexLocker l(&mutex_);
    int c = ch & 7;
    std::erase_if(voices_, [&](auto& x) { return x.channel == c; });
}
void QtAudioEngine::stopAll() {
    QMutexLocker l(&mutex_);
    voices_.clear();
}
void QtAudioEngine::setMasterVolume(uint8_t v) {
    QMutexLocker l(&mutex_);
    master_ = float(v) / 255.f;
}
void QtAudioEngine::setChannelVolume(int c, uint8_t v) {
    QMutexLocker l(&mutex_);
    channelVolumes_[c & 7] = float(v) / 255.f;
}
void QtAudioEngine::setChannelPan(int c, int8_t p) {
    QMutexLocker l(&mutex_);
    channelPans_[c & 7] = float(p) / 64.f;
}
void QtAudioEngine::render(float* l, float* r, int frames) {
    QMutexLocker lock(&mutex_);
    double rate = std::max(1, format_.sampleRate());
    for (int f = 0; f < frames; f++) {
        float L = 0, R = 0;
        for (auto& v : voices_)
            if (v.active) {
                float s = 0;
                if (v.kind == Kind::Oscillator) {
                    double p = std::fmod(v.phase, 1.0);
                    s = float(4 * std::abs(p - .5) - 1) * .45f;
                    v.phase += v.frequency / rate;
                } else if (v.kind == Kind::Synth) {
                    double phase = std::fmod(v.phase, 1.0);
                    switch (v.synth.waveform & 0x03u) {
                    case 0:
                        s = float(phase < 0.5 ? phase * 4.0 - 1.0 : 3.0 - phase * 4.0) * 0.7f;
                        break;
                    case 1:
                        s = float(phase * 2.0 - 1.0) * 0.7f;
                        break;
                    case 2: {
                        double threshold = double((v.synth.pulseWidth & 0x0fu) + 1u) / 17.0;
                        s = phase < threshold ? 0.7f : -0.7f;
                        break;
                    }
                    default: {
                        if (phase + v.frequency / rate >= 1.0) {
                            uint32_t feedback = ((v.noiseState >> 22) ^ (v.noiseState >> 17)) & 1u;
                            v.noiseState = ((v.noiseState << 1) | feedback) & 0x7fffffu;
                            if (v.noiseState == 0)
                                v.noiseState = 0x7ffff8u;
                        }
                        s = (float((v.noiseState >> 7) & 0xffffu) / 32767.5f - 1.f) * 0.7f;
                        break;
                    }
                    }
                    static constexpr std::array<float, 16> cutoff = {384.f,
                                                                     512.f,
                                                                     704.f,
                                                                     960.f,
                                                                     1280.f,
                                                                     1696.f,
                                                                     2208.f,
                                                                     2848.f,
                                                                     3616.f,
                                                                     4512.f,
                                                                     5536.f,
                                                                     6688.f,
                                                                     7936.f,
                                                                     9280.f,
                                                                     10752.f,
                                                                     12288.f};
                    static constexpr std::array<float, 4> damping = {32767.f / 32768.f, 0.75f, 0.5f, 0.25f};
                    float coefficient = cutoff[v.synth.cutoff & 0x0fu] / 32768.f;
                    v.filterLow += coefficient * v.filterBand;
                    float high = s - v.filterLow - damping[v.synth.resonance & 0x03u] * v.filterBand;
                    v.filterBand += coefficient * high;
                    s = std::clamp(v.filterLow, -1.f, 1.f);
                    v.phase = std::fmod(phase + v.frequency / rate, 1.0);
                } else {
                    int pos = int(v.position);
                    if (pos >= int(v.samples.size())) {
                        if (v.loopStart >= 0 && v.loopEnd > v.loopStart &&
                            v.loopStart < int(v.samples.size()))
                            v.position = v.loopStart;
                        else {
                            v.active = false;
                            continue;
                        }
                    }
                    pos = std::min(int(v.position), int(v.samples.size()) - 1);
                    s = v.samples[pos];
                    v.position += v.increment;
                    if (v.loopStart >= 0 && v.loopEnd > v.loopStart && v.position >= v.loopEnd)
                        v.position = v.loopStart + (v.position - v.loopEnd);
                }
                int c = v.channel & 7;
                float vol = v.volume * channelVolumes_[c] * master_,
                      pan = std::clamp(v.pan + channelPans_[c], -1.f, 1.f);
                L += s * vol * std::sqrt((1 - pan) * .5f);
                R += s * vol * std::sqrt((1 + pan) * .5f);
            }
        l[f] = std::tanh(L);
        r[f] = std::tanh(R);
    }
    std::erase_if(voices_, [](auto& v) { return !v.active; });
}
void QtAudioEngine::captureWaveform(const float* left, const float* right, int frames) {
    QMutexLocker lock(&mutex_);
    const int waveformFrames = std::min(frames, int(waveformLeft_.size()));
    const int waveformStart = frames - waveformFrames;
    waveformLeft_.fill(0.f);
    waveformRight_.fill(0.f);
    for (int index = 0; index < waveformFrames; ++index) {
        waveformLeft_[size_t(index)] = left[waveformStart + index];
        waveformRight_[size_t(index)] = right[waveformStart + index];
    }
}
std::vector<float> QtAudioEngine::waveformLeft() const {
    QMutexLocker lock(&mutex_);
    return {waveformLeft_.begin(), waveformLeft_.end()};
}
std::vector<float> QtAudioEngine::waveformRight() const {
    QMutexLocker lock(&mutex_);
    return {waveformRight_.begin(), waveformRight_.end()};
}
void QtAudioEngine::encode(char* dst, int frames, const std::vector<float>& x) {
    int ch = std::max(1, format_.channelCount());
    auto sf = format_.sampleFormat();
    if (sf == QAudioFormat::Float) {
        auto* p = reinterpret_cast<float*>(dst);
        std::copy(x.begin(), x.end(), p);
    } else if (sf == QAudioFormat::Int16) {
        auto* p = reinterpret_cast<qint16*>(dst);
        for (size_t i = 0; i < x.size(); i++)
            p[i] = qint16(std::clamp(x[i], -1.f, 1.f) * 32767);
    } else if (sf == QAudioFormat::Int32) {
        auto* p = reinterpret_cast<qint32*>(dst);
        for (size_t i = 0; i < x.size(); i++)
            p[i] = qint32(std::clamp(x[i], -1.f, 1.f) * 2147483647.f);
    } else if (sf == QAudioFormat::UInt8) {
        auto* p = reinterpret_cast<quint8*>(dst);
        for (size_t i = 0; i < x.size(); i++)
            p[i] = quint8(std::clamp(x[i] * 127.f + 128.f, 0.f, 255.f));
    } else
        std::memset(dst, 0, format_.bytesForFrames(frames));
    (void)ch;
}
QtAudioEngine::DeviceStatus QtAudioEngine::deviceStatus() const {
    QMutexLocker lock(&mutex_);
    DeviceStatus status;
    status.device = QMediaDevices::defaultAudioOutput().description();
    if (sink_) {
        status.state = int(sink_->state());
        status.processedUs = sink_->processedUSecs();
    }
    status.firmwareFrames = firmwareFramesPlayed_;
    status.firmwareHash = firmwareHash_;
    status.queuedFrames = qint64(firmwarePcm_.size() / 2);
    status.droppedFrames = firmwareDroppedFrames_;
    status.underrunDeviceFrames = firmwareUnderrunDeviceFrames_;
    return status;
}
void QtAudioEngine::clearFirmwarePcm() {
    QMutexLocker lock(&mutex_);
    firmwarePcm_.clear();
    firmwarePosition_ = 0;
    firmwareStreaming_ = false;
}
void QtAudioEngine::pushFirmwarePcm(const std::vector<int16_t>& stereo) {
    if (stereo.empty())
        return;
    ensureStarted();
    QMutexLocker lock(&mutex_);
    firmwareStreaming_ = true;
    firmwarePcm_.insert(firmwarePcm_.end(), stereo.begin(), stereo.end());
    constexpr size_t limit = 22050; // one second of stereo frames (two values each)
    if (firmwarePcm_.size() > limit * 2) {
        const size_t excess = firmwarePcm_.size() - limit * 2;
        firmwareDroppedFrames_ += qint64(excess / 2);
        firmwarePcm_.erase(firmwarePcm_.begin(), firmwarePcm_.begin() + std::ptrdiff_t(excess));
    }
}
void QtAudioEngine::mixFirmwarePcm(float* left, float* right, int frames) {
    // The firmware engine's frames, stepped through at 22050 Hz (linear between samples). Each
    // queue frame is two int16 values, so reading a pair of frames needs four queued values.
    QMutexLocker lock(&mutex_);
    const double step = FirmwarePcmRate / std::max(1, format_.sampleRate());
    int served = 0;
    for (; served < frames && firmwarePcm_.size() >= 4; ++served) {
        const double fraction = firmwarePosition_;
        left[served] += float((firmwarePcm_[0] * (1 - fraction) + firmwarePcm_[2] * fraction) / 32768.0);
        right[served] += float((firmwarePcm_[1] * (1 - fraction) + firmwarePcm_[3] * fraction) / 32768.0);
        firmwarePosition_ += step;
        while (firmwarePosition_ >= 1 && firmwarePcm_.size() >= 4) {
            for (int side = 0; side < 2; ++side) {
                firmwareHash_ ^= quint16(firmwarePcm_.front());
                firmwareHash_ *= 1099511628211ull;
                firmwarePcm_.pop_front();
            }
            ++firmwareFramesPlayed_;
            firmwarePosition_ -= 1;
        }
    }
    if (firmwareStreaming_)
        firmwareUnderrunDeviceFrames_ += frames - served;
}
qint64 QtAudioEngine::readData(char* data, qint64 maxlen) {
    if (format_.bytesPerFrame() <= 0)
        return 0;
    int frames = int(maxlen / format_.bytesPerFrame());
    if (frames <= 0)
        return 0;
    {
        // While the firmware engine streams, hand the device only the frames its queue can fill: the device
        // buffer then holds the queued sound itself instead of silence padded after it. An empty queue still
        // gets a full request of silence (counted as an underrun), so the device never stalls.
        QMutexLocker lock(&mutex_);
        if (firmwareStreaming_ && voices_.empty()) {
            const double step = FirmwarePcmRate / std::max(1, format_.sampleRate());
            // Interpolation reads a pair of queued frames, so the last queued frame cannot start one.
            const double readable = double(firmwarePcm_.size() / 2) - 1.0 - firmwarePosition_;
            const int servable = readable > 0 ? int(readable / step) : 0;
            if (servable > 0)
                frames = std::min(frames, servable);
        }
    }
    std::vector<float> L(frames), R(frames);
    render(L.data(), R.data(), frames);
    mixFirmwarePcm(L.data(), R.data(), frames);
    captureWaveform(L.data(), R.data(), frames); // after the mix: telemetry shows what is played
    int ch = std::max(1, format_.channelCount());
    std::vector<float> x(size_t(frames) * ch);
    for (int f = 0; f < frames; f++)
        for (int c = 0; c < ch; c++)
            x[size_t(f) * ch + c] = (c == 0 ? L[f] : (c == 1 ? R[f] : (L[f] + R[f]) * .5f));
    encode(data, frames, x);
    return format_.bytesForFrames(frames);
}
