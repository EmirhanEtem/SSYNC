#pragma once
#ifndef AURAMIX_OBOE_AUDIO_STREAM_H
#define AURAMIX_OBOE_AUDIO_STREAM_H

namespace auramix {
class AudioEngine;
void createOboeStream(AudioEngine& engine);
bool startOboeStream();
void stopOboeStream();
void destroyOboeStream();
} // namespace auramix

#endif
