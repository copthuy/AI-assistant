"""Patch ESP32-audioI2S 2.0.6 for the VOV radio stations.

The upstream library has three problems for this project:

1. VOV Giao Thông is MPEG-1 Layer III inside MPEG-TS (PMT stream type 0x03).
   Upstream only recognises AAC PIDs, so it stays silent.
2. For m3u8 playback it resets the codec to AAC for every 2-second segment and
   re-clears the MP3 decoder, which makes the MP3 station stutter.
3. Its internal volume table tops out at half PCM scale because playSample()
   already halves the samples.

The patches are idempotent and fail the build if the pinned library source no
longer matches the expected patterns.
"""

from pathlib import Path

Import("env")

TS_SENTINEL = "AUDIO_I2S_TS_MP3_FIX"
VOLUME_SENTINEL = "AUDIO_I2S_VOLUME_BOOST"
PREAMP_SENTINEL = "AUDIO_I2S_RADIO_PREAMP"
CODEC_SENTINEL = "AUDIO_I2S_TS_CODEC_PERSIST_LOOP"
HDR_CODEC_SENTINEL = "AUDIO_I2S_TS_CODEC_PERSIST_HDR"

# ---------------------------------------------------------------------------
# 1. MP3-in-TS detection
# ---------------------------------------------------------------------------
PMT_OLD = """\
                    if(streamType == 0x0F || streamType == 0x11) {
                        if(m_f_Log) log_i("AAC PID discover");
                        pidOfAAC= elementaryPID;
                    }
"""

PMT_NEW = """\
                    // AUDIO_I2S_TS_MP3_FIX: VOV Giao Thông uses MP3 (0x03)
                    // in MPEG-TS, not AAC (0x0F/0x11).
                    if(streamType == 0x0F || streamType == 0x11 ||
                       streamType == 0x03 || streamType == 0x04) {
                        if(m_f_Log) log_i("Audio PID discover");
                        pidOfAAC = elementaryPID;
                        if(streamType == 0x03 || streamType == 0x04) {
                            m_codec = CODEC_MP3;
                            m_tsCodec = CODEC_MP3; // AUDIO_I2S_TS_CODEC_PERSIST
                        }
                        else {
                            m_tsCodec = CODEC_AAC; // AUDIO_I2S_TS_CODEC_PERSIST
                        }
                    }
"""

# ---------------------------------------------------------------------------
# 2. Keep the detected codec across HLS segments and do not clear the MP3
#    decoder every segment.
# ---------------------------------------------------------------------------
LOOP_OLD = """\
            case HTTP_RESPONSE_HEADER:
                playAudioData(); // fill I2S DMA buffer
                parseHttpResponseHeader();
                m_codec = CODEC_AAC;
                break;
"""

LOOP_NEW = """\
            case HTTP_RESPONSE_HEADER:
                playAudioData(); // fill I2S DMA buffer
                parseHttpResponseHeader();
                // AUDIO_I2S_TS_CODEC_PERSIST_LOOP: keep MP3 across HLS segments.
                m_codec = m_tsCodec;
                break;
"""

MP3INIT_OLD = """\
        case CODEC_MP3:
            if(!MP3Decoder_AllocateBuffers()) goto exit;
            AUDIO_INFO("MP3Decoder has been initialized, free Heap: %u bytes", ESP.getFreeHeap());
            InBuff.changeMaxBlockSize(m_frameSizeMP3);
            break;
"""

MP3INIT_NEW = """\
        case CODEC_MP3:
            // AUDIO_I2S_TS_CODEC_PERSIST: allocate once, not per segment.
            if(!m_mp3Ready) {
                if(!MP3Decoder_AllocateBuffers()) goto exit;
                m_mp3Ready = true;
                AUDIO_INFO("MP3Decoder has been initialized, free Heap: %u bytes", ESP.getFreeHeap());
                InBuff.changeMaxBlockSize(m_frameSizeMP3);
            }
            break;
"""

AACINIT_OLD = """\
        case CODEC_AAC:
            if(!AACDecoder_IsInit()){
                if(!AACDecoder_AllocateBuffers()) goto exit;
                AUDIO_INFO("AACDecoder has been initialized, free Heap: %u bytes", ESP.getFreeHeap());
                InBuff.changeMaxBlockSize(m_frameSizeAAC);
            }
            break;
"""

AACINIT_NEW = """\
        case CODEC_AAC:
            if(!AACDecoder_IsInit()){
                if(!AACDecoder_AllocateBuffers()) goto exit;
                AUDIO_INFO("AACDecoder has been initialized, free Heap: %u bytes", ESP.getFreeHeap());
                InBuff.changeMaxBlockSize(m_frameSizeAAC);
            }
            // AUDIO_I2S_TS_MP3_FIX: a TS segment may switch us to MP3 after
            // its PMT is parsed, so keep the MP3 decoder ready.
            if(m_f_ts && !m_mp3Ready) {
                if(!MP3Decoder_AllocateBuffers()) goto exit;
                m_mp3Ready = true;
            }
            break;
"""

DEFAULTS_OLD = """\
    InBuff.resetBuffer();
    MP3Decoder_FreeBuffers();
    FLACDecoder_FreeBuffers();
    AACDecoder_FreeBuffers();
"""

DEFAULTS_NEW = """\
    InBuff.resetBuffer();
    MP3Decoder_FreeBuffers();
    m_mp3Ready = false; // AUDIO_I2S_TS_CODEC_PERSIST
    m_tsCodec = CODEC_AAC; // AUDIO_I2S_TS_CODEC_PERSIST
    FLACDecoder_FreeBuffers();
    AACDecoder_FreeBuffers();
"""

MCODEC_OLD = """\
    uint8_t         m_codec = CODEC_NONE;           //
"""

MCODEC_NEW = """\
    uint8_t         m_codec = CODEC_NONE;           //
    uint8_t         m_tsCodec = CODEC_AAC;          // AUDIO_I2S_TS_CODEC_PERSIST_HDR
    bool            m_mp3Ready = false;             // AUDIO_I2S_TS_CODEC_PERSIST_HDR
"""

# ---------------------------------------------------------------------------
# 3. Correct the half-scale volume table
# ---------------------------------------------------------------------------
VOLUME_OLD = """\
    const uint8_t volumetable[22]={   0,  1,  2,  3,  4 , 6 , 8, 10, 12, 14, 17,
                                     20, 23, 27, 30 ,34, 38, 43 ,48, 52, 58, 64}; //22 elements
"""

VOLUME_NEW = """\
    // AUDIO_I2S_VOLUME_BOOST: playSample() halves PCM before this stage, so
    // upstream's maximum (64) is only half scale. Restore near-full scale at
    // the top step so the radio is not needlessly quiet.
    const uint8_t volumetable[22]={   0,  2,  4,  6,  8, 12, 16, 20, 24, 28, 34,
                                     40, 46, 54, 60, 66, 72, 80, 90, 100, 110, 120}; //22 elements
"""

# ---------------------------------------------------------------------------
# 4. Per-station software preamp with hard limiting
# ---------------------------------------------------------------------------
DECL_OLD = """\
    void setVolume(uint8_t vol);
"""

DECL_NEW = """\
    void setVolume(uint8_t vol);
    void setSoftwareGain(float gain); // AUDIO_I2S_RADIO_PREAMP
"""

MEMBER_OLD = """\
    uint8_t         m_vol=64;                       // volume
"""

MEMBER_NEW = """\
    uint8_t         m_vol=64;                       // volume
    float           m_softwareGain = 1.0f;          // AUDIO_I2S_RADIO_PREAMP
"""

SETVOL_OLD = """\
void Audio::setVolume(uint8_t vol) { // vol 22 steps, 0...21
    if(vol > 21) vol = 21;
    m_vol = volumetable[vol];
}
"""

SETVOL_NEW = """\
void Audio::setVolume(uint8_t vol) { // vol 22 steps, 0...21
    if(vol > 21) vol = 21;
    m_vol = volumetable[vol];
}
//----------------------------------------------------------------------------------------------------------------------
// AUDIO_I2S_RADIO_PREAMP: per-station boost for the quiet VOV AAC streams.
void Audio::setSoftwareGain(float gain) {
    if(gain < 1.0f)  gain = 1.0f;
    if(gain > 32.0f) gain = 32.0f;
    m_softwareGain = gain;
}
"""

GAIN_OLD = """\
    v[LEFTCHANNEL] = (s[LEFTCHANNEL]  * (m_vol - l)) >> 6;
    v[RIGHTCHANNEL]= (s[RIGHTCHANNEL] * (m_vol - r)) >> 6;

    return (v[LEFTCHANNEL] << 16) | (v[RIGHTCHANNEL] & 0xffff);
"""

GAIN_NEW = """\
    v[LEFTCHANNEL] = (s[LEFTCHANNEL]  * (m_vol - l)) >> 6;
    v[RIGHTCHANNEL]= (s[RIGHTCHANNEL] * (m_vol - r)) >> 6;

    // AUDIO_I2S_RADIO_PREAMP: boost quiet stations, then hard-limit so the
    // packed 16-bit I2S words never wrap around.
    if(m_softwareGain != 1.0f) {
        v[LEFTCHANNEL]  = (int32_t)((float)v[LEFTCHANNEL]  * m_softwareGain);
        v[RIGHTCHANNEL] = (int32_t)((float)v[RIGHTCHANNEL] * m_softwareGain);
    }
    if(v[LEFTCHANNEL]  >  32767) v[LEFTCHANNEL]  =  32767;
    if(v[LEFTCHANNEL]  < -32768) v[LEFTCHANNEL]  = -32768;
    if(v[RIGHTCHANNEL] >  32767) v[RIGHTCHANNEL] =  32767;
    if(v[RIGHTCHANNEL] < -32768) v[RIGHTCHANNEL] = -32768;

    return (v[LEFTCHANNEL] << 16) | (v[RIGHTCHANNEL] & 0xffff);
"""


def find_audio_src():
    libdeps = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")
    for candidate in libdeps.glob("*/src/Audio.cpp"):
        try:
            text = candidate.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        if "ts_parsePacket" in text and "InBuff.changeMaxBlockSize(m_frameSizeAAC)" in text:
            return candidate.parent
    return None


def replace_once(text, old, new, description):
    if old not in text:
        raise RuntimeError(
            "ESP32-audioI2S %s changed; update tools/patch_audio_i2s.py" % description
        )
    return text.replace(old, new, 1)


def apply_patch():
    src = find_audio_src()
    if src is None:
        raise RuntimeError(
            "ESP32-audioI2S sources not found; cannot apply radio patches"
        )

    source = src / "Audio.cpp"
    text = source.read_text(encoding="utf-8")

    if TS_SENTINEL not in text:
        text = replace_once(text, PMT_OLD, PMT_NEW, "PMT parsing")

    if CODEC_SENTINEL not in text:
        text = replace_once(text, LOOP_OLD, LOOP_NEW, "m3u8 loop")
        text = replace_once(text, MP3INIT_OLD, MP3INIT_NEW, "MP3 decoder init")
        text = replace_once(text, DEFAULTS_OLD, DEFAULTS_NEW, "setDefaults")
        text = replace_once(text, AACINIT_OLD, AACINIT_NEW, "AAC decoder init")

    if PREAMP_SENTINEL not in text:
        text = replace_once(text, SETVOL_OLD, SETVOL_NEW, "setVolume")
        text = replace_once(text, GAIN_OLD, GAIN_NEW, "Gain")
    source.write_text(text, encoding="utf-8")

    header = src / "Audio.h"
    htext = header.read_text(encoding="utf-8")
    if VOLUME_SENTINEL not in htext:
        htext = replace_once(htext, VOLUME_OLD, VOLUME_NEW, "volume table")
    if PREAMP_SENTINEL not in htext:
        htext = replace_once(htext, DECL_OLD, DECL_NEW, "setVolume declaration")
        htext = replace_once(htext, MEMBER_OLD, MEMBER_NEW, "volume member")
    if HDR_CODEC_SENTINEL not in htext:
        htext = replace_once(htext, MCODEC_OLD, MCODEC_NEW, "codec member")
    header.write_text(htext, encoding="utf-8")

    print("Patched ESP32-audioI2S for radio: %s" % src)


# Patch as early as possible, and once more right before the build in case the
# library manager reinstalled it during this invocation.
try:
    if find_audio_src() is not None:
        apply_patch()
except Exception as exc:  # noqa: BLE001 - surfaced again by the build action
    print("ESP32-audioI2S early patch skipped: %s" % exc)

env.AddPreAction("buildprog", lambda *args, **kwargs: apply_patch())
