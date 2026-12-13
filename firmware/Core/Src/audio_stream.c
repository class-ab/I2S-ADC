/*
 * This module bridges two independent audio timelines:
 *   - USB playback packets are queued for the SAI transmit DMA.
 *   - SAI receive DMA samples are queued for USB capture packets.
 *
 * DMA callbacks do the time-critical sample movement. AudioStream_Task()
 * performs the slower USB FIFO work from the main loop, keeping USB-stack
 * calls out of the audio DMA interrupt context.
 */
#include "audio_stream.h"

/* TinyUSB supplies the UAC2 audio FIFO, feedback, and interface helpers. */
#include "tusb.h"

/* memset() clears audio buffers and ring state during startup. */
#include <string.h>

/* Audio and packet-format constants. A stereo PCM frame is one L/R pair. */
#define AUDIO_SAMPLE_RATE_HZ             48000U
#define AUDIO_CHANNEL_COUNT              2U
/* USB PCM is packed as two consecutive 16-bit samples per stereo frame. */
#define AUDIO_USB_FRAME_BYTES            (AUDIO_CHANNEL_COUNT * sizeof(int16_t))
/* At full speed, 196 bytes accommodates 49 stereo 16-bit frames per packet. */
#define AUDIO_USB_MAX_PACKET_BYTES       196U
#define AUDIO_USB_PACKET_FRAMES          49U
/* Each half of the circular SAI DMA buffer represents exactly 1 ms at 48 kHz. */
#define AUDIO_DMA_FRAMES_PER_HALF        48U
/* The SAI peripheral uses two 32-bit slots even though USB carries 16-bit PCM. */
#define AUDIO_DMA_WORDS_PER_HALF         (AUDIO_DMA_FRAMES_PER_HALF * AUDIO_CHANNEL_COUNT)
/* Circular DMA has two halves, so its complete transfer is twice one half. */
#define AUDIO_DMA_WORD_COUNT             (AUDIO_DMA_WORDS_PER_HALF * 2U)
/* ADC knob readings map linearly from mute to unity gain in Q15 format. */
#define AUDIO_VOLUME_ADC_MAX             4095U
#define AUDIO_GAIN_Q15_UNITY             32768U
/* Power-of-two ring size makes index wrapping a fast bit-mask operation. */
#define AUDIO_RING_CAPACITY_FRAMES       512U
#define AUDIO_RING_MASK                  (AUDIO_RING_CAPACITY_FRAMES - 1U)
/* Delay starting playback until this many USB frames provide underrun margin. */
#define AUDIO_PLAYBACK_TARGET_FRAMES     256U
/* Update the asynchronous USB feedback rate every four milliseconds. */
#define AUDIO_FEEDBACK_UPDATE_MS         4U
/* Feedback correction sensitivity and hard limit, in parts per million. */
#define AUDIO_FEEDBACK_GAIN_PPM_PER_FRAME 50
#define AUDIO_FEEDBACK_MAX_CORRECTION_PPM 10000

/* TinyUSB audio function IDs identify the playback/capture functions. */
#define AUDIO_PLAYBACK_FUNCTION_ID       0U
#define AUDIO_CAPTURE_FUNCTION_ID        1U
/* UAC2 interface numbers used to recognize host stream start/stop requests. */
#define AUDIO_PLAYBACK_INTERFACE         1U
#define AUDIO_CAPTURE_INTERFACE          3U

typedef struct
{
  /* Signed 16-bit PCM sample for the left side of this stereo frame. */
  int16_t left;
  /* Signed 16-bit PCM sample for the right side of this stereo frame. */
  int16_t right;
} AudioFrame;

/*
 * Each ring has exactly one producer and one consumer:
 *   playback: main loop produces USB frames; SAI TX DMA callback consumes them
 *   capture: SAI RX DMA callback produces frames; main loop consumes them
 *
 * A power-of-two capacity allows cheap wraparound. One entry remains unused to
 * distinguish full from empty. 32-bit indices are naturally atomic on Cortex-M4.
 */
typedef struct
{
  /* Sample storage; one slot is deliberately left unused to detect "full". */
  AudioFrame frames[AUDIO_RING_CAPACITY_FRAMES];
  /* Producer writes a completed frame here, then publishes the new index. */
  volatile uint32_t write_index;
  /* Consumer reads this frame, then advances the read index. */
  volatile uint32_t read_index;
} AudioFrameRing;

/* Main loop writes playback samples; the SAI TX DMA interrupt reads them. */
static AudioFrameRing playback_ring;
/* SAI RX DMA interrupt writes capture samples; the main loop reads them. */
static AudioFrameRing capture_ring;

/*
 * SAI data words are 32-bit, two per stereo frame. Each array holds two DMA
 * halves because the peripheral uses circular DMA and alternates between them.
 */
static uint32_t sai_tx_dma_buffer[AUDIO_DMA_WORD_COUNT];
static uint32_t sai_rx_dma_buffer[AUDIO_DMA_WORD_COUNT];

/*
 * Packet storage is static rather than automatic, avoiding large stack
 * allocations in the continuously running audio service loop.
 */
static int16_t usb_playback_packet[AUDIO_USB_PACKET_FRAMES * AUDIO_CHANNEL_COUNT];
static int16_t usb_capture_packet[AUDIO_DMA_FRAMES_PER_HALF * AUDIO_CHANNEL_COUNT];

/* Host-selected stream state; callbacks and the main loop both inspect it. */
static volatile uint8_t playback_active;
/* Set only after enough playback frames are queued to safely start output. */
static volatile uint8_t playback_running;
static volatile uint8_t capture_active;

/* Shared with the DMA callbacks; the main loop updates all three together. */
static volatile uint16_t xlr_input_gain_q15;
static volatile uint16_t line_input_gain_q15;
static volatile uint16_t output_gain_q15;

/* Diagnostic counts help distinguish underruns, USB drops, and capture overruns. */
static volatile uint32_t playback_underrun_frames;
static volatile uint32_t playback_usb_drop_frames;
static volatile uint32_t capture_overrun_frames;
static volatile uint32_t sai_errors;
/* Timestamp of the most recent feedback update, used for a stable update rate. */
static uint32_t last_feedback_update_ms;

static uint8_t ring_push(AudioFrameRing *ring, AudioFrame frame)
{
  /* Snapshot the producer-owned index before calculating the next slot. */
  uint32_t write_index = ring->write_index;
  /* Masking wraps the index at the ring capacity without an expensive divide. */
  uint32_t next_index = (write_index + 1U) & AUDIO_RING_MASK;

  /* If advancing would meet the consumer, the ring is full; reject this frame. */
  if (next_index == ring->read_index)
  {
    return 0U;
  }

  /* Store all sample bytes before publishing the new write position. */
  ring->frames[write_index] = frame;
  /* Ensure the frame write becomes visible before the index update. */
  __DMB();
  /* Publishing this index makes the completed frame available to the consumer. */
  ring->write_index = next_index;
  /* Nonzero tells the caller the frame was accepted. */
  return 1U;
}

static uint8_t ring_pop(AudioFrameRing *ring, AudioFrame *frame)
{
  /* Snapshot the consumer-owned index before checking for available data. */
  uint32_t read_index = ring->read_index;

  /* Equal indices mean the producer has not published an unread frame. */
  if (read_index == ring->write_index)
  {
    return 0U;
  }

  /* Ensure the producer's published sample data is visible before reading it. */
  __DMB();
  /* Copy one complete stereo frame to the caller's storage. */
  *frame = ring->frames[read_index];
  /* Finish reading the slot before making it reusable by the producer. */
  __DMB();
  /* Release the consumed slot by advancing the consumer index. */
  ring->read_index = (read_index + 1U) & AUDIO_RING_MASK;
  /* Nonzero tells the caller that a frame was copied. */
  return 1U;
}

static uint32_t ring_available(const AudioFrameRing *ring)
{
  /* Take one snapshot of each index; concurrent movement can change the next read. */
  uint32_t write_index = ring->write_index;
  uint32_t read_index = ring->read_index;

  /* Masked subtraction computes the occupied distance across wraparound. */
  return (write_index - read_index) & AUDIO_RING_MASK;
}

static void ring_clear(AudioFrameRing *ring)
{
  /* Remember whether interrupts were already disabled before this function. */
  uint32_t primask = __get_PRIMASK();
  /* Prevent DMA callbacks from changing ring indices while they are reset. */
  __disable_irq();
  /* Advancing the reader to the writer discards all queued frames at once. */
  ring->read_index = ring->write_index;
  /* Make the cleared state visible before restoring interrupt state. */
  __DMB();
  /* Restore the caller's prior interrupt state rather than always enabling IRQs. */
  __set_PRIMASK(primask);
}

static uint32_t pcm16_to_sai_word(int16_t sample)
{
  /*
   * Convert signed PCM to 32-bit unsigned representation, then shift it into
   * bits 31..16. The TAC5242/SAI configuration carries each 16-bit sample in
   * the upper half of a 32-bit SAI slot.
   */
  return ((uint32_t)(int32_t)sample) << 16U;
}

static int16_t sai_word_to_pcm16(uint32_t word)
{
  /* Discard the unused lower 16 bits and retain the transmitted PCM bits. */
  uint16_t upper_word = (uint16_t)(word >> 16U);
  /* Explicitly restore the sign without relying on an out-of-range unsigned cast. */
  int32_t signed_sample = (upper_word & 0x8000U) != 0U
                            ? (int32_t)upper_word - 65536
                            : (int32_t)upper_word;

  /* The reconstructed value is now in the valid signed 16-bit PCM range. */
  return (int16_t)signed_sample;
}

static int16_t apply_gain_q15(int16_t sample, uint16_t gain_q15)
{
  int32_t scaled = (int32_t)sample * (int32_t)gain_q15;

  /* Round to nearest while keeping signed PCM in range from mute to unity. */
  if (scaled >= 0)
  {
    scaled += (int32_t)(AUDIO_GAIN_Q15_UNITY / 2U);
  }
  else
  {
    scaled -= (int32_t)(AUDIO_GAIN_Q15_UNITY / 2U);
  }

  return (int16_t)(scaled / (int32_t)AUDIO_GAIN_Q15_UNITY);
}

static void fill_transmit_half(uint32_t offset)
{
  /* Count actual ring reads so missing playback samples can be reported. */
  uint32_t frames_read = 0U;
  uint16_t gain_q15 = output_gain_q15;

  /* Rewrite exactly one half; offset selects the half DMA has just finished. */
  for (uint32_t frame_index = 0U; frame_index < AUDIO_DMA_FRAMES_PER_HALF; ++frame_index)
  {
    /* A zero-initialized frame is intentional silence if playback is not ready. */
    AudioFrame frame = {0, 0};

    /* Consume audio only after the host stream is active and the ring is primed. */
    if (playback_running != 0U && ring_pop(&playback_ring, &frame) != 0U)
    {
      ++frames_read;
    }

    /* Write the left PCM sample to the left 32-bit SAI slot. */
    sai_tx_dma_buffer[offset + (frame_index * AUDIO_CHANNEL_COUNT)] =
      pcm16_to_sai_word(apply_gain_q15(frame.left, gain_q15));
    /* The following slot carries the right PCM sample. */
    sai_tx_dma_buffer[offset + (frame_index * AUDIO_CHANNEL_COUNT) + 1U] =
      pcm16_to_sai_word(apply_gain_q15(frame.right, gain_q15));
  }

  /* Any unfilled slots while playback is running were emitted as silence. */
  if (playback_running != 0U && frames_read < AUDIO_DMA_FRAMES_PER_HALF)
  {
    /* Record the precise number of missing stereo frames for diagnostics. */
    playback_underrun_frames += AUDIO_DMA_FRAMES_PER_HALF - frames_read;
  }
}

static void capture_receive_half(uint32_t offset)
{
  /* Do not enqueue samples until the host has selected the capture stream. */
  if (capture_active == 0U)
  {
    return;
  }

  uint16_t left_gain_q15 = xlr_input_gain_q15;
  uint16_t right_gain_q15 = line_input_gain_q15;

  /* Convert every completed DMA frame and publish it to the capture ring. */
  for (uint32_t frame_index = 0U; frame_index < AUDIO_DMA_FRAMES_PER_HALF; ++frame_index)
  {
    /* The receive DMA buffer uses interleaved left/right 32-bit words. */
    uint32_t word_index = offset + (frame_index * AUDIO_CHANNEL_COUNT);
    /* Convert the upper 16 bits of each SAI slot back to signed PCM. */
    AudioFrame frame =
    {
      apply_gain_q15(sai_word_to_pcm16(sai_rx_dma_buffer[word_index]),
                     left_gain_q15),
      apply_gain_q15(sai_word_to_pcm16(sai_rx_dma_buffer[word_index + 1U]),
                     right_gain_q15)
    };

    /* If the main loop fell behind, preserve existing data and count the loss. */
    if (ring_push(&capture_ring, frame) == 0U)
    {
      ++capture_overrun_frames;
    }
  }
}

static void update_playback_feedback(void)
{
  /* HAL_GetTick() supplies milliseconds for pacing this slow control loop. */
  uint32_t now_ms = HAL_GetTick();

  /* Feedback need not change every main-loop iteration; update every 4 ms. */
  if ((uint32_t)(now_ms - last_feedback_update_ms) < AUDIO_FEEDBACK_UPDATE_MS)
  {
    return;
  }
  /* Save this update time; unsigned subtraction remains safe across tick wrap. */
  last_feedback_update_ms = now_ms;

  /* Positive error means the playback queue is below its desired fill level. */
  int32_t fill_error = (int32_t)AUDIO_PLAYBACK_TARGET_FRAMES -
                       (int32_t)ring_available(&playback_ring);
  /*
   * Convert queue-fill error to a signed 16.16 sample-rate correction.
   * 64-bit intermediates prevent overflow in the fixed-point multiplication.
   */
  int64_t correction = (int64_t)fill_error *
                       ((int64_t)AUDIO_SAMPLE_RATE_HZ << 16U) *
                       AUDIO_FEEDBACK_GAIN_PPM_PER_FRAME / 1000000LL;
  /* Convert the configured ppm ceiling to the same 16.16 units. */
  int64_t maximum_correction =
    ((int64_t)AUDIO_SAMPLE_RATE_HZ << 16U) *
    AUDIO_FEEDBACK_MAX_CORRECTION_PPM / 1000000LL;

  /* Clamp the proportional correction so a temporary queue error cannot run away. */
  if (correction > maximum_correction)
  {
    correction = maximum_correction;
  }
  else if (correction < -maximum_correction)
  {
    correction = -maximum_correction;
  }

  /* Report nominal 48 kHz plus correction so the USB host tracks SAI's clock. */
  (void)tud_audio_n_fb_set(
    AUDIO_PLAYBACK_FUNCTION_ID,
    (uint32_t)(((int64_t)AUDIO_SAMPLE_RATE_HZ << 16U) + correction));
}

HAL_StatusTypeDef AudioStream_Start(SAI_HandleTypeDef *sai_tx,
                                    SAI_HandleTypeDef *sai_rx)
{
  /* Start with empty queues and zero samples, so initial output is silent. */
  memset(&playback_ring, 0, sizeof(playback_ring));
  memset(&capture_ring, 0, sizeof(capture_ring));
  memset(sai_tx_dma_buffer, 0, sizeof(sai_tx_dma_buffer));
  memset(sai_rx_dma_buffer, 0, sizeof(sai_rx_dma_buffer));

  /* USB must select each alternate setting before either stream is active. */
  playback_active = 0U;
  playback_running = 0U;
  capture_active = 0U;
  /* Clear diagnostic counters so they describe this run, not stale memory. */
  playback_underrun_frames = 0U;
  playback_usb_drop_frames = 0U;
  capture_overrun_frames = 0U;
  sai_errors = 0U;
  /* The first feedback update is allowed after the normal update interval. */
  last_feedback_update_ms = HAL_GetTick();

  /*
   * Arm receive DMA first so synchronized SAI block B is ready before block A
   * begins supplying the master bit clock and frame-sync signals.
   */
  if (HAL_SAI_Receive_DMA(sai_rx, (uint8_t *)sai_rx_dma_buffer,
                          AUDIO_DMA_WORD_COUNT) != HAL_OK)
  {
    return HAL_ERROR;
  }

  /* Start master transmit DMA only after the synchronized receiver is armed. */
  if (HAL_SAI_Transmit_DMA(sai_tx, (uint8_t *)sai_tx_dma_buffer,
                           AUDIO_DMA_WORD_COUNT) != HAL_OK)
  {
    /* Stop RX if TX failed, so a partially started audio interface is avoided. */
    (void)HAL_SAI_DMAStop(sai_rx);
    return HAL_ERROR;
  }

  /* Both DMA directions are running and their initial state is ready. */
  return HAL_OK;
}

void AudioStream_Task(void)
{
  /* Reused for packet byte counts to avoid unnecessary stack variables. */
  uint16_t available_bytes;

  /*
   * Drain USB OUT data promptly. Playback is consumed even before the stream
   * is active so stale endpoint data cannot accumulate in TinyUSB's FIFO.
   */
  while ((available_bytes = tud_audio_n_available(AUDIO_PLAYBACK_FUNCTION_ID)) >=
         AUDIO_USB_FRAME_BYTES)
  {
    /* Never read more than the static packet buffer can hold. */
    uint16_t bytes_to_read = available_bytes;
    if (bytes_to_read > AUDIO_USB_MAX_PACKET_BYTES)
    {
      bytes_to_read = AUDIO_USB_MAX_PACKET_BYTES;
    }

    /* Do not split a stereo frame; only request a whole number of L/R pairs. */
    bytes_to_read = (uint16_t)(bytes_to_read -
                               (bytes_to_read % AUDIO_USB_FRAME_BYTES));
    /* Defensive exit: there is no complete frame to read after alignment. */
    if (bytes_to_read == 0U)
    {
      break;
    }

    /* Copy the aligned packet from TinyUSB's playback FIFO into local storage. */
    uint16_t bytes_read = tud_audio_n_read(AUDIO_PLAYBACK_FUNCTION_ID,
                                           usb_playback_packet,
                                           bytes_to_read);
    /* USB bytes become stereo frames for ring-buffer insertion. */
    uint16_t frames_read = (uint16_t)(bytes_read / AUDIO_USB_FRAME_BYTES);

    /* Queue received playback only while the host has selected the stream. */
    if (playback_active != 0U)
    {
      for (uint16_t frame_index = 0U; frame_index < frames_read; ++frame_index)
      {
        /* USB stores samples interleaved: left first, then right. */
        AudioFrame frame =
        {
          usb_playback_packet[frame_index * AUDIO_CHANNEL_COUNT],
          usb_playback_packet[(frame_index * AUDIO_CHANNEL_COUNT) + 1U]
        };

        /* A full ring drops this new frame rather than corrupting unread audio. */
        if (ring_push(&playback_ring, frame) == 0U)
        {
          ++playback_usb_drop_frames;
        }
      }
    }
  }

  /*
   * Prime playback before consuming samples. The DMA keeps emitting silence
   * until a short safety buffer is ready, avoiding startup underruns. 256
   * frames are about 5.33 ms at 48 kHz, providing a modest scheduling margin.
   */
  if (playback_active != 0U && playback_running == 0U &&
      ring_available(&playback_ring) >= AUDIO_PLAYBACK_TARGET_FRAMES)
  {
    /* The DMA callback may now consume queued samples instead of silence. */
    playback_running = 1U;
  }

  /*
   * Send capture only when the host selected the stream, TinyUSB is mounted,
   * and the endpoint FIFO can accept one complete 48-frame packet.
   */
  if (capture_active != 0U &&
      tud_audio_n_mounted(AUDIO_CAPTURE_FUNCTION_ID) &&
      tu_fifo_remaining(tud_audio_n_get_ep_in_ff(AUDIO_CAPTURE_FUNCTION_ID)) >=
        sizeof(usb_capture_packet))
  {
    /* Wait for one complete DMA half so the USB packet contains 48 frames. */
    if (ring_available(&capture_ring) >= AUDIO_DMA_FRAMES_PER_HALF)
    {
      /* Convert the ring's frame structure into USB's packed L/R sample array. */
      for (uint32_t frame_index = 0U;
           frame_index < AUDIO_DMA_FRAMES_PER_HALF;
           ++frame_index)
      {
        AudioFrame frame;
        /* The availability check guarantees a frame; the RX callback only adds. */
        (void)ring_pop(&capture_ring, &frame);
        /* Write left then right to match the USB stereo PCM format. */
        usb_capture_packet[frame_index * AUDIO_CHANNEL_COUNT] = frame.left;
        usb_capture_packet[(frame_index * AUDIO_CHANNEL_COUNT) + 1U] = frame.right;
      }

      /* Queue this packet for the next USB IN transaction. */
      (void)tud_audio_n_write(AUDIO_CAPTURE_FUNCTION_ID,
                              usb_capture_packet,
                              sizeof(usb_capture_packet));
    }
  }
  else
  {
    /*
     * If capture is inactive, unmounted, or has no room for a full packet,
     * discard queued samples instead of delivering stale audio later.
     */
    AudioFrame discarded_frame;
    while (ring_pop(&capture_ring, &discarded_frame) != 0U)
    {
    }
  }

  /* Feedback applies only to the active playback function on a connected host. */
  if (playback_active != 0U &&
      tud_audio_n_mounted(AUDIO_PLAYBACK_FUNCTION_ID))
  {
    update_playback_feedback();
  }
}

void AudioStream_SetVolumes(uint16_t xlr_input, uint16_t line_input, uint16_t output)
{
  if (xlr_input > AUDIO_VOLUME_ADC_MAX) {
    xlr_input = AUDIO_VOLUME_ADC_MAX;
  }
  if (line_input > AUDIO_VOLUME_ADC_MAX) {
    line_input = AUDIO_VOLUME_ADC_MAX;
  }
  if (output > AUDIO_VOLUME_ADC_MAX) {
    output = AUDIO_VOLUME_ADC_MAX;
  }

  uint16_t xlr_gain_q15 = (uint16_t)(((uint32_t)xlr_input * AUDIO_GAIN_Q15_UNITY + (AUDIO_VOLUME_ADC_MAX / 2U)) / AUDIO_VOLUME_ADC_MAX);
  uint16_t line_gain_q15 = (uint16_t)(((uint32_t)line_input * AUDIO_GAIN_Q15_UNITY + (AUDIO_VOLUME_ADC_MAX / 2U)) / AUDIO_VOLUME_ADC_MAX);
  uint16_t output_gain = (uint16_t)(((uint32_t)output * AUDIO_GAIN_Q15_UNITY + (AUDIO_VOLUME_ADC_MAX / 2U)) / AUDIO_VOLUME_ADC_MAX);

  // Keep a DMA callback from observing a mixture of old and new levels
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  xlr_input_gain_q15 = xlr_gain_q15;
  line_input_gain_q15 = line_gain_q15;
  output_gain_q15 = output_gain;
  __DMB();
  __set_PRIMASK(primask);
}

void AudioStream_GetStats(AudioStreamStats *stats)
{
  /* A null destination is invalid; returning avoids dereferencing it. */
  if (stats == NULL)
  {
    return;
  }

  /* Copy counters so the caller can inspect them without accessing internals. */
  stats->playback_underrun_frames = playback_underrun_frames;
  stats->playback_usb_drop_frames = playback_usb_drop_frames;
  stats->capture_overrun_frames = capture_overrun_frames;
  stats->sai_errors = sai_errors;
}

bool tud_audio_set_itf_close_ep_cb(uint8_t rhport,
                                   tusb_control_request_t const *request)
{
  /* wIndex identifies the interface; its low byte is the interface number. */
  uint8_t interface_number = tu_u16_low(request->wIndex);

  /* TinyUSB supplies this parameter, but this callback does not need it. */
  (void)rhport;

  /* Closing playback must stop queuing samples and discard its old queue. */
  if (interface_number == AUDIO_PLAYBACK_INTERFACE)
  {
    playback_active = 0U;
    playback_running = 0U;
    ring_clear(&playback_ring);
  }
  /* Closing capture similarly stops the producer-to-USB path and clears it. */
  else if (interface_number == AUDIO_CAPTURE_INTERFACE)
  {
    capture_active = 0U;
    ring_clear(&capture_ring);
  }

  /* Accept the close request; there is no alternate-setting data to return. */
  return true;
}

bool tud_audio_set_itf_cb(uint8_t rhport,
                          tusb_control_request_t const *request)
{
  /* Read which UAC2 interface the host is changing. */
  uint8_t interface_number = tu_u16_low(request->wIndex);
  /* Alternate setting zero is idle; one is the audio streaming alternate. */
  uint8_t alternate_setting = tu_u16_low(request->wValue);

  /* The callback does not use TinyUSB's root-port number. */
  (void)rhport;

  /* Reset playback state on every setting change to avoid stale samples. */
  if (interface_number == AUDIO_PLAYBACK_INTERFACE)
  {
    ring_clear(&playback_ring);
    playback_running = 0U;
    /* Only alternate setting one means that the host opened playback. */
    playback_active = (alternate_setting == 1U) ? 1U : 0U;
  }
  /* Capture has its own interface and independent activation state. */
  else if (interface_number == AUDIO_CAPTURE_INTERFACE)
  {
    ring_clear(&capture_ring);
    /* Only alternate setting one means that the host opened capture. */
    capture_active = (alternate_setting == 1U) ? 1U : 0U;
  }

  /* Accept the host's interface change. */
  return true;
}

void tud_umount_cb(void)
{
  /* USB disconnect invalidates both host-selected streams. */
  playback_active = 0U;
  playback_running = 0U;
  capture_active = 0U;
  /* Discard queued data so reconnecting cannot replay an old packet. */
  ring_clear(&playback_ring);
  ring_clear(&capture_ring);
}

void HAL_SAI_TxHalfCpltCallback(SAI_HandleTypeDef *hsai)
{
  /* This shared HAL callback must ignore other SAI blocks, if any are added. */
  if (hsai->Instance == SAI1_Block_A)
  {
    /* DMA has finished the first half, so refill it for its next playback turn. */
    fill_transmit_half(0U);
  }
}

void HAL_SAI_TxCpltCallback(SAI_HandleTypeDef *hsai)
{
  /* The same global callback can be invoked for different SAI instances. */
  if (hsai->Instance == SAI1_Block_A)
  {
    /* Full-transfer completion means the second half is now safe to refill. */
    fill_transmit_half(AUDIO_DMA_WORDS_PER_HALF);
  }
}

void HAL_SAI_RxHalfCpltCallback(SAI_HandleTypeDef *hsai)
{
  /* Only SAI1 block B carries the codec's incoming capture samples. */
  if (hsai->Instance == SAI1_Block_B)
  {
    /* Copy the first completed half before DMA reuses that memory. */
    capture_receive_half(0U);
  }
}

void HAL_SAI_RxCpltCallback(SAI_HandleTypeDef *hsai)
{
  /* Ignore completion notifications from any peripheral other than SAI1 B. */
  if (hsai->Instance == SAI1_Block_B)
  {
    /* The second half starts immediately after the first half's word count. */
    capture_receive_half(AUDIO_DMA_WORDS_PER_HALF);
  }
}

void HAL_SAI_ErrorCallback(SAI_HandleTypeDef *hsai)
{
  /* Count errors from either audio direction, but not unrelated SAI devices. */
  if (hsai->Instance == SAI1_Block_A || hsai->Instance == SAI1_Block_B)
  {
    /* Keep ISR work small: record the event for later inspection only. */
    ++sai_errors;
  }
}
