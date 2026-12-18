#include "audio_player.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

// Writes a valid minimal PCM 16-bit WAV file for offline self-testing.
bool write_pcm16_wav(const std::string& path, int sampleRate, int channels,
                     const std::vector<int16_t>& samples) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    const uint32_t dataBytes = uint32_t(samples.size() * sizeof(int16_t));
    const uint32_t riffSize = 36u + dataBytes;
    const uint16_t audioFmt = 1u;
    const uint16_t numCh = uint16_t(channels);
    const uint32_t rate = uint32_t(sampleRate);
    const uint16_t bitsPerSample = 16u;
    const uint16_t blockAlign = uint16_t(numCh * (bitsPerSample / 8u));
    const uint32_t byteRate = rate * blockAlign;

    auto put32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto put16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };

    f.write("RIFF", 4);
    put32(riffSize);
    f.write("WAVEfmt ", 8);
    put32(16u);
    put16(audioFmt);
    put16(numCh);
    put32(rate);
    put32(byteRate);
    put16(blockAlign);
    put16(bitsPerSample);
    f.write("data", 4);
    put32(dataBytes);
    if (!samples.empty()) {
        f.write(reinterpret_cast<const char*>(samples.data()), std::streamsize(dataBytes));
    }
    return bool(f);
}

bool near(float a, float b, float eps = 1e-2f) { return std::fabs(a - b) <= eps; }

} // namespace

int main() {
    desktop::AudioPlayer player;
    if (!player.init(true)) {
        std::cerr << "init(true) failed\n";
        return 1;
    }

    // 1. Create a 22050 Hz stereo constant +0.5 WAV for SFX and a 48000 Hz mono +0.25 WAV for BGM.
    const std::string sfxPath = "we_s1_test_sfx.wav";
    const std::string bgmPath = "we_s1_test_bgm.wav";
    const std::string introPath = "we_s1_test_intro.wav";
    const std::string badPath = "we_s1_test_bad.wav";

    std::vector<int16_t> sfxSamples(2205 * 2, int16_t(16384)); // 0.1 s stereo @ 22050 Hz (~0.5)
    std::vector<int16_t> bgmSamples(480, int16_t(8192));       // 0.01 s mono @ 48000 Hz (~0.25)
    std::vector<int16_t> introSamples(240, int16_t(16384));    // 0.005 s mono @ 48000 Hz (~0.5)
    if (!write_pcm16_wav(sfxPath, 22050, 2, sfxSamples) ||
        !write_pcm16_wav(bgmPath, 48000, 1, bgmSamples) ||
        !write_pcm16_wav(introPath, 48000, 1, introSamples)) {
        std::cerr << "failed to write test wavs\n";
        return 1;
    }
    {
        std::ofstream bad(badPath, std::ios::binary | std::ios::trunc);
        bad << "NOT_A_WAV_FILE";
    }

    // 2. Load valid WAVs and verify conversion & rejection of corrupt/missing files.
    if (!player.load_wav_cue(waterengine::audio::AudioCueId::CastSlash, sfxPath)) {
        std::cerr << "load_wav_cue(valid) failed\n";
        return 1;
    }
    if (player.load_wav_cue(waterengine::audio::AudioCueId::CastSlash, badPath)) {
        std::cerr << "load_wav_cue(bad) unexpectedly succeeded\n";
        return 1;
    }
    if (player.load_wav_cue(waterengine::audio::AudioCueId::CastSlash, "nonexistent_we_s1.wav")) {
        std::cerr << "load_wav_cue(missing) unexpectedly succeeded\n";
        return 1;
    }
    if (!player.load_bgm_wav(bgmPath) || !player.has_bgm()) {
        std::cerr << "load_bgm_wav(valid) failed\n";
        return 1;
    }
    if (player.load_bgm_wav(badPath) || !player.has_bgm()) {
        std::cerr << "load_bgm_wav(bad) corrupted state\n";
        return 1;
    }

    // 3. Test BGM looping across wrap boundary (480-sample BGM rendered for 960 samples).
    player.set_volumes(1.0f, 1.0f, 0.5f); // BGM effective = 0.25 * 0.5 = 0.125
    player.set_bgm_playing(true, true);
    float buf[960]{};
    if (player.render_mix_samples(buf, 960) != 960) {
        std::cerr << "BGM render_mix_samples returned 0\n";
        return 1;
    }
    const float expectedBgm = std::tanh(0.125f);
    if (!near(buf[10], expectedBgm) || !near(buf[900], expectedBgm)) {
        std::cerr << "BGM wrap/volume mismatch: got " << buf[10] << ", " << buf[900]
                  << " expected " << expectedBgm << "\n";
        return 1;
    }

    // 3b. Test intro -> loop sequence: intro is played once, then loop clip repeats.
    {
        desktop::AudioPlayer seqPlayer;
        if (!seqPlayer.init(true)) {
            std::cerr << "sequence init(true) failed\n";
            return 1;
        }
        if (!seqPlayer.load_bgm_sequence(introPath, bgmPath) || !seqPlayer.has_bgm() ||
            !seqPlayer.bgm_intro_active()) {
            std::cerr << "load_bgm_sequence(valid) failed\n";
            return 1;
        }
        if (seqPlayer.load_bgm_sequence(badPath, bgmPath) || !seqPlayer.has_bgm()) {
            std::cerr << "load_bgm_sequence(bad intro) corrupted state\n";
            return 1;
        }
        seqPlayer.set_volumes(1.0f, 1.0f, 0.5f); // intro 0.5*0.5=0.25, loop 0.25*0.5=0.125
        seqPlayer.set_bgm_playing(true, true);
        float seqBuf[720]{};
        if (seqPlayer.render_mix_samples(seqBuf, 720) != 720) {
            std::cerr << "sequence render_mix_samples returned 0\n";
            return 1;
        }
        if (!near(seqBuf[10], std::tanh(0.25f)) || !near(seqBuf[239], std::tanh(0.25f)) ||
            !near(seqBuf[240], std::tanh(0.125f)) || !near(seqBuf[719], std::tanh(0.125f)) ||
            seqPlayer.bgm_intro_active()) {
            std::cerr << "BGM intro->loop boundary mismatch: got " << seqBuf[10] << ", "
                      << seqBuf[239] << ", " << seqBuf[240] << ", " << seqBuf[719] << "\n";
            return 1;
        }
        float loopBuf[480]{};
        if (seqPlayer.render_mix_samples(loopBuf, 480) != 480 || !near(loopBuf[0], std::tanh(0.125f))) {
            std::cerr << "BGM loop after intro mismatch\n";
            return 1;
        }
    }

    // 3c. Generic BGM low-pass + gain envelope (W2): bypass, attack, release.
    {
        const std::string altPath = "we_s1_test_alt_bgm.wav";
        std::vector<int16_t> alt(480);
        for (size_t i = 0; i < alt.size(); ++i) alt[i] = int16_t((i & 1u) ? 8192 : -8192);
        if (!write_pcm16_wav(altPath, 48000, 1, alt)) {
            std::cerr << "failed to write alternating bgm wav\n";
            return 1;
        }
        desktop::AudioPlayer fp;
        if (!fp.init(true) || !fp.load_bgm_wav(altPath)) {
            std::cerr << "filter player setup failed\n";
            return 1;
        }
        fp.set_volumes(1.0f, 1.0f, 0.5f); // effective amplitude 0.25
        fp.set_bgm_playing(true, true);
        float plain[16]{};
        if (fp.render_mix_samples(plain, 16) != 16 || !near(std::fabs(plain[0]), std::tanh(0.125f), 0.02f)) {
            std::cerr << "neutral filter bypass mismatch: plain0=" << plain[0] << " expected=" << std::tanh(0.125f) << "\n";
            return 1;
        }
        // Attack 20ms: cutoff ramps 24000 -> 200Hz, gain 1.0 -> 0.5.
        fp.set_bgm_filter(200.0f, 0.5f, 20, 80);
        if (!fp.bgm_filter_active()) {
            std::cerr << "filter did not report active\n";
            return 1;
        }
        float quiet[2400]{};
        if (fp.render_mix_samples(quiet, 2400) != 2400) {
            std::cerr << "filtered render returned 0\n";
            return 1;
        }
        if (!near(fp.bgm_filter_cutoff_hz(), 200.0f, 1.0f) || !near(fp.bgm_filter_gain(), 0.5f, 0.01f)) {
            std::cerr << "filter envelope did not reach target: hz=" << fp.bgm_filter_cutoff_hz()
                      << " gain=" << fp.bgm_filter_gain() << "\n";
            return 1;
        }
        // The alternating square wave is strongly attenuated by a 200 Hz one-pole.
        float tailPeak = 0.0f;
        for (size_t i = 1600; i < 2400; ++i) tailPeak = std::max(tailPeak, std::fabs(quiet[i]));
        if (tailPeak >= 0.12f) {
            std::cerr << "low-pass did not attenuate high-frequency BGM: peak=" << tailPeak << "\n";
            return 1;
        }
        // Release 80ms back to neutral: exact bypass restored.
        fp.set_bgm_filter(24000.0f, 1.0f, 20, 80);
        float back[4800]{};
        if (fp.render_mix_samples(back, 4800) != 4800 ||
            !near(fp.bgm_filter_cutoff_hz(), 24000.0f, 1.0f) || !near(fp.bgm_filter_gain(), 1.0f, 0.001f) ||
            fp.bgm_filter_active()) {
            std::cerr << "filter release did not restore neutral\n";
            return 1;
        }
        std::remove(altPath.c_str());
    }

    // 4. Test concurrent SFX + BGM mixing, volume clamping, and rollback dedup.
    player.set_volumes(0.8f, 0.5f, 0.5f); // master=0.8, sfx=0.4, bgm=0.4
    player.trigger({10u, 1u, waterengine::audio::AudioCueId::CastSlash}, 1.0f);
    if (player.render_mix_samples(buf, 960) != 960) {
        std::cerr << "SFX+BGM mix returned 0\n";
        return 1;
    }
    // Expected mid-buffer value: tanh(0.25 * bgm(0.4) + 0.5 * sfx(0.4) * scheduler_master_gain(0.35)).
    const float expectedMix = std::tanh(0.25f * 0.4f + 0.5f * 0.4f * player.scheduler().config().master_gain);
    if (!near(buf[480], expectedMix, 0.03f)) {
        std::cerr << "SFX+BGM mix mismatch: got " << buf[480] << " expected " << expectedMix << "\n";
        return 1;
    }
    // Simulate rollback to tick 10 after playback and re-emit same cue: must deduplicate.
    player.on_rollback(10u);
    player.trigger({10u, 1u, waterengine::audio::AudioCueId::CastSlash}, 1.0f);
    if (player.scheduler().deduped_count() != 1u) {
        std::cerr << "rollback dedup failed\n";
        return 1;
    }

    // 5. Test suspend mutes output cleanly and resumes without crash.
    player.set_suspended(true);
    if (player.render_mix_samples(buf, 960) != 0) {
        std::cerr << "suspended player emitted samples\n";
        return 1;
    }
    player.set_suspended(false);
    player.set_bgm_playing(false);
    if (player.render_mix_samples(buf, 960) != 0) {
        std::cerr << "stopped BGM with no voices emitted samples\n";
        return 1;
    }

    std::remove(sfxPath.c_str());
    std::remove(bgmPath.c_str());
    std::remove(introPath.c_str());
    std::remove(badPath.c_str());
    std::cout << "WE-S1 PASS: wav_resample=22050x2->48000x1 bgm_loop=ok bgm_sequence=ok mix_tanh=ok dedup=1\n";
    return 0;
}
