#ifndef AUDIO_STREAM_H
#define AUDIO_STREAM_H

#include "stm32f4xx_hal.h"

#include <stdint.h>

typedef struct
{
  uint32_t playback_underrun_frames;
  uint32_t playback_usb_drop_frames;
  uint32_t capture_overrun_frames;
  uint32_t sai_errors;
} AudioStreamStats;

/*
 * Initialize the audio rings and start the SAI circular-DMA transfers.
 * The receive block is started before the transmit block so SAI1_B is ready
 * when master block A begins generating BCLK and frame sync.
 */
HAL_StatusTypeDef AudioStream_Start(SAI_HandleTypeDef *sai_tx,
                                    SAI_HandleTypeDef *sai_rx);

/* Move complete USB audio frames between TinyUSB's endpoint FIFOs and SAI DMA. */
void AudioStream_Task(void);

/* Set XLR input, line input, and stereo output levels from 12-bit ADC values. */
void AudioStream_SetVolumes(uint16_t xlr_input, uint16_t line_input,
                            uint16_t output);

/* Snapshot counters that are useful to inspect while debugging in the IDE. */
void AudioStream_GetStats(AudioStreamStats *stats);

#endif /* AUDIO_STREAM_H */
