#include "tusb.h"

#include <string.h>

/* Development identity only; replace with the project's assigned VID/PID. */
#define USB_VID                         0xCafeU
#define USB_PID                         0x4010U
#define USB_BCD                         0x0100U

#define STRING_ID_MANUFACTURER          1U
#define STRING_ID_PRODUCT               2U
#define STRING_ID_SERIAL                3U
#define STRING_ID_PLAYBACK              4U
#define STRING_ID_CAPTURE               5U

#define AUDIO_CLOCK_SOURCE_ENTITY_ID    4U
#define AUDIO_INPUT_TERMINAL_ENTITY_ID  1U
#define AUDIO_OUTPUT_TERMINAL_ENTITY_ID 3U
#define AUDIO_STEREO_CHANNELS           2U
#define AUDIO_PCM_BYTES_PER_SAMPLE      2U
#define AUDIO_PCM_BITS_PER_SAMPLE       16U
#define AUDIO_SAMPLE_RATE_HZ            48000U
#define AUDIO_FS_MAX_PACKET_BYTES       196U

/*
 * A UAC2 function contains an AudioControl interface and one AudioStreaming
 * interface. Two functions are used because TinyUSB 0.21's audio driver maps
 * one streaming endpoint direction to each audio function.
 */
#define AUDIO_FUNCTION_DESC_LEN ( \
  TUD_AUDIO20_DESC_IAD_LEN + \
  TUD_AUDIO20_DESC_STD_AC_LEN + \
  TUD_AUDIO20_DESC_CS_AC_LEN + \
  TUD_AUDIO20_DESC_CLK_SRC_LEN + \
  TUD_AUDIO20_DESC_INPUT_TERM_LEN + \
  TUD_AUDIO20_DESC_OUTPUT_TERM_LEN + \
  (2U * TUD_AUDIO20_DESC_STD_AS_LEN) + \
  TUD_AUDIO20_DESC_CS_AS_INT_LEN + \
  TUD_AUDIO20_DESC_TYPE_I_FORMAT_LEN + \
  TUD_AUDIO20_DESC_STD_AS_ISO_EP_LEN + \
  TUD_AUDIO20_DESC_CS_AS_ISO_EP_LEN)

#define AUDIO_PLAYBACK_DESC_LEN \
  (AUDIO_FUNCTION_DESC_LEN + TUD_AUDIO20_DESC_STD_AS_ISO_FB_EP_LEN)
#define AUDIO_CONFIG_DESC_LEN \
  (TUD_CONFIG_DESC_LEN + AUDIO_PLAYBACK_DESC_LEN + AUDIO_FUNCTION_DESC_LEN)
#define AUDIO_CLOCK_SOURCE_CONTROLS ( \
  (AUDIO20_CTRL_R << AUDIO20_CLOCK_SOURCE_CTRL_CLK_FRQ_POS) | \
  (AUDIO20_CTRL_R << AUDIO20_CLOCK_SOURCE_CTRL_CLK_VAL_POS))
#define AUDIO_STEREO_CHANNEL_CONFIG ( \
  AUDIO20_CHANNEL_CONFIG_FRONT_LEFT | AUDIO20_CHANNEL_CONFIG_FRONT_RIGHT)

enum
{
  AUDIO_CONTROL_PLAYBACK_INTERFACE = 0U,
  AUDIO_STREAM_PLAYBACK_INTERFACE = 1U,
  AUDIO_CONTROL_CAPTURE_INTERFACE = 2U,
  AUDIO_STREAM_CAPTURE_INTERFACE = 3U,
  AUDIO_INTERFACE_COUNT = 4U
};

static tusb_desc_device_t const device_descriptor =
{
  .bLength = sizeof(tusb_desc_device_t),
  .bDescriptorType = TUSB_DESC_DEVICE,
  .bcdUSB = 0x0200,
  .bDeviceClass = TUSB_CLASS_MISC,
  .bDeviceSubClass = MISC_SUBCLASS_COMMON,
  .bDeviceProtocol = MISC_PROTOCOL_IAD,
  .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
  .idVendor = USB_VID,
  .idProduct = USB_PID,
  .bcdDevice = USB_BCD,
  .iManufacturer = STRING_ID_MANUFACTURER,
  .iProduct = STRING_ID_PRODUCT,
  .iSerialNumber = STRING_ID_SERIAL,
  .bNumConfigurations = 1
};

/*
 * The codec's SAI clock and the host's USB SOF clock are independent. Playback
 * therefore uses an asynchronous OUT endpoint and explicit feedback; capture
 * uses variable-size asynchronous IN packets.
 */
static uint8_t const configuration_descriptor[] =
{
  TUD_CONFIG_DESCRIPTOR(1, AUDIO_INTERFACE_COUNT, 0, AUDIO_CONFIG_DESC_LEN,
                        0U, 100),

  /* Playback function: host USB OUT -> stereo DAC input through SAI1_A. */
  TUD_AUDIO20_DESC_IAD(AUDIO_CONTROL_PLAYBACK_INTERFACE, 2, 0),
  TUD_AUDIO20_DESC_STD_AC(AUDIO_CONTROL_PLAYBACK_INTERFACE, 0, 0),
  TUD_AUDIO20_DESC_CS_AC(
    0x0200, AUDIO20_FUNC_DESKTOP_SPEAKER,
    TUD_AUDIO20_DESC_CLK_SRC_LEN +
      TUD_AUDIO20_DESC_INPUT_TERM_LEN +
      TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
    AUDIO20_CS_AS_INTERFACE_CTRL_LATENCY_POS),
  TUD_AUDIO20_DESC_CLK_SRC(
    AUDIO_CLOCK_SOURCE_ENTITY_ID,
    AUDIO20_CLOCK_SOURCE_ATT_INT_FIX_CLK,
    AUDIO_CLOCK_SOURCE_CONTROLS,
    AUDIO_INPUT_TERMINAL_ENTITY_ID, 0),
  TUD_AUDIO20_DESC_INPUT_TERM(
    AUDIO_INPUT_TERMINAL_ENTITY_ID, AUDIO_TERM_TYPE_USB_STREAMING,
    0, AUDIO_CLOCK_SOURCE_ENTITY_ID, AUDIO_STEREO_CHANNELS,
    AUDIO_STEREO_CHANNEL_CONFIG, 0, AUDIO20_CTRL_NONE, 0),
  TUD_AUDIO20_DESC_OUTPUT_TERM(
    AUDIO_OUTPUT_TERMINAL_ENTITY_ID, AUDIO_TERM_TYPE_OUT_DESKTOP_SPEAKER,
    0, AUDIO_INPUT_TERMINAL_ENTITY_ID, AUDIO_CLOCK_SOURCE_ENTITY_ID,
    0, 0),
  TUD_AUDIO20_DESC_STD_AS_INT(AUDIO_STREAM_PLAYBACK_INTERFACE, 0, 0, 0),
  TUD_AUDIO20_DESC_STD_AS_INT(AUDIO_STREAM_PLAYBACK_INTERFACE, 1, 2,
                              STRING_ID_PLAYBACK),
  TUD_AUDIO20_DESC_CS_AS_INT(
    AUDIO_INPUT_TERMINAL_ENTITY_ID, AUDIO20_CTRL_NONE,
    AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM,
    AUDIO_STEREO_CHANNELS, AUDIO_STEREO_CHANNEL_CONFIG, 0),
  TUD_AUDIO20_DESC_TYPE_I_FORMAT(AUDIO_PCM_BYTES_PER_SAMPLE,
                                 AUDIO_PCM_BITS_PER_SAMPLE),
  TUD_AUDIO20_DESC_STD_AS_ISO_EP(
    0x01,
    TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS |
      TUSB_ISO_EP_ATT_DATA,
    AUDIO_FS_MAX_PACKET_BYTES, 1),
  TUD_AUDIO20_DESC_CS_AS_ISO_EP(
    AUDIO20_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK,
    AUDIO20_CTRL_NONE,
    AUDIO20_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_UNDEFINED, 0),
  TUD_AUDIO20_DESC_STD_AS_ISO_FB_EP(0x82, 4, 1),

  /* Capture function: stereo ADC output through SAI1_B -> host USB IN. */
  TUD_AUDIO20_DESC_IAD(AUDIO_CONTROL_CAPTURE_INTERFACE, 2, 0),
  TUD_AUDIO20_DESC_STD_AC(AUDIO_CONTROL_CAPTURE_INTERFACE, 0, 0),
  TUD_AUDIO20_DESC_CS_AC(
    0x0200, AUDIO20_FUNC_MICROPHONE,
    TUD_AUDIO20_DESC_CLK_SRC_LEN +
      TUD_AUDIO20_DESC_INPUT_TERM_LEN +
      TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
    AUDIO20_CS_AS_INTERFACE_CTRL_LATENCY_POS),
  TUD_AUDIO20_DESC_CLK_SRC(
    AUDIO_CLOCK_SOURCE_ENTITY_ID,
    AUDIO20_CLOCK_SOURCE_ATT_INT_FIX_CLK,
    AUDIO_CLOCK_SOURCE_CONTROLS,
    AUDIO_INPUT_TERMINAL_ENTITY_ID, 0),
  TUD_AUDIO20_DESC_INPUT_TERM(
    AUDIO_INPUT_TERMINAL_ENTITY_ID, AUDIO_TERM_TYPE_IN_GENERIC_MIC,
    AUDIO_OUTPUT_TERMINAL_ENTITY_ID, AUDIO_CLOCK_SOURCE_ENTITY_ID,
    AUDIO_STEREO_CHANNELS, AUDIO_STEREO_CHANNEL_CONFIG,
    0, AUDIO20_CTRL_NONE, 0),
  TUD_AUDIO20_DESC_OUTPUT_TERM(
    AUDIO_OUTPUT_TERMINAL_ENTITY_ID, AUDIO_TERM_TYPE_USB_STREAMING,
    AUDIO_INPUT_TERMINAL_ENTITY_ID, AUDIO_INPUT_TERMINAL_ENTITY_ID,
    AUDIO_CLOCK_SOURCE_ENTITY_ID, 0, 0),
  TUD_AUDIO20_DESC_STD_AS_INT(AUDIO_STREAM_CAPTURE_INTERFACE, 0, 0, 0),
  TUD_AUDIO20_DESC_STD_AS_INT(AUDIO_STREAM_CAPTURE_INTERFACE, 1, 1,
                              STRING_ID_CAPTURE),
  TUD_AUDIO20_DESC_CS_AS_INT(
    AUDIO_OUTPUT_TERMINAL_ENTITY_ID, AUDIO20_CTRL_NONE,
    AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM,
    AUDIO_STEREO_CHANNELS, AUDIO_STEREO_CHANNEL_CONFIG, 0),
  TUD_AUDIO20_DESC_TYPE_I_FORMAT(AUDIO_PCM_BYTES_PER_SAMPLE,
                                 AUDIO_PCM_BITS_PER_SAMPLE),
  TUD_AUDIO20_DESC_STD_AS_ISO_EP(
    0x81,
    TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS |
      TUSB_ISO_EP_ATT_DATA,
    AUDIO_FS_MAX_PACKET_BYTES, 1),
  TUD_AUDIO20_DESC_CS_AS_ISO_EP(
    AUDIO20_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK,
    AUDIO20_CTRL_NONE,
    AUDIO20_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_UNDEFINED, 0)
};

static const audio20_control_cur_4_t clock_frequency_current =
{
  .bCur = (int32_t)AUDIO_SAMPLE_RATE_HZ
};

static const audio20_control_range_4_n_t(1) clock_frequency_range =
{
  .wNumSubRanges = 1,
  .subrange =
  {
    {
      .bMin = (int32_t)AUDIO_SAMPLE_RATE_HZ,
      .bMax = (int32_t)AUDIO_SAMPLE_RATE_HZ,
      .bRes = 0U
    }
  }
};

static const audio20_control_cur_1_t clock_valid_current =
{
  .bCur = 1
};

uint8_t const *tud_descriptor_device_cb(void)
{
  return (uint8_t const *)&device_descriptor;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
  return (index == 0U) ? configuration_descriptor : NULL;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
  static uint16_t string_descriptor[32];
  static const char *const strings[] =
  {
    "",
    "Open Audio",
    "F446 Stereo Interface",
    "00000001",
    "Stereo Playback",
    "Stereo Capture"
  };
  size_t character_count;

  (void)langid;

  if (index == 0U)
  {
    string_descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8U) | 4U);
    string_descriptor[1] = 0x0409U;
    return string_descriptor;
  }

  if (index >= (sizeof(strings) / sizeof(strings[0])))
  {
    return NULL;
  }

  character_count = strlen(strings[index]);
  if (character_count > 31U)
  {
    character_count = 31U;
  }

  string_descriptor[0] =
    (uint16_t)((TUSB_DESC_STRING << 8U) | (2U + (2U * character_count)));
  for (size_t i = 0U; i < character_count; ++i)
  {
    string_descriptor[i + 1U] = (uint16_t)strings[index][i];
  }

  return string_descriptor;
}

bool tud_audio_get_req_entity_cb(uint8_t rhport,
                                 tusb_control_request_t const *request)
{
  uint8_t entity_id = tu_u16_high(request->wIndex);
  uint8_t control_selector = tu_u16_high(request->wValue);

  if (entity_id != AUDIO_CLOCK_SOURCE_ENTITY_ID)
  {
    return false;
  }

  if (control_selector == AUDIO20_CS_CTRL_SAM_FREQ)
  {
    if (request->bRequest == AUDIO20_CS_REQ_CUR)
    {
      return tud_audio_buffer_and_schedule_control_xfer(
        rhport, request, (void *)&clock_frequency_current,
        sizeof(clock_frequency_current));
    }

    if (request->bRequest == AUDIO20_CS_REQ_RANGE)
    {
      return tud_audio_buffer_and_schedule_control_xfer(
        rhport, request, (void *)&clock_frequency_range,
        sizeof(clock_frequency_range));
    }
  }
  else if (control_selector == AUDIO20_CS_CTRL_CLK_VALID &&
           request->bRequest == AUDIO20_CS_REQ_CUR)
  {
    return tud_audio_buffer_and_schedule_control_xfer(
      rhport, request, (void *)&clock_valid_current,
      sizeof(clock_valid_current));
  }

  return false;
}

void tud_audio_feedback_params_cb(uint8_t function_id,
                                  uint8_t alternate_setting,
                                  audio_feedback_params_t *feedback)
{
  (void)function_id;
  (void)alternate_setting;

  /*
   * App code supplies feedback manually from the SAI playback ring occupancy.
   * sample_freq is still required by TinyUSB to calculate valid bounds.
   */
  feedback->method = AUDIO_FEEDBACK_METHOD_DISABLED;
  feedback->sample_freq = AUDIO_SAMPLE_RATE_HZ;
}

void tud_mount_cb(void)
{
  /* Seed the first explicit-feedback packet before the host starts playback. */
  (void)tud_audio_n_fb_set(0U, AUDIO_SAMPLE_RATE_HZ << 16U);
}
