#ifndef INC_TUSB_CONFIG_H_
#define INC_TUSB_CONFIG_H_

/*
 * TinyUSB device configuration for the STM32F446 OTG FS peripheral.
 *
 * Audio is exposed as two UAC2 functions because the bundled TinyUSB audio
 * driver supports one data endpoint direction per function:
 *   function 0: stereo USB playback -> SAI1 Block A -> TAC5242 DAC
 *   function 1: TAC5242 ADC -> SAI1 Block B -> stereo USB capture
 */

#define CFG_TUSB_MCU                  OPT_MCU_STM32F4
#define CFG_TUSB_RHPORT0_MODE         (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)
#define CFG_TUD_MAX_SPEED             OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE        64

#define CFG_TUD_AUDIO                 2
#define CFG_TUD_AUDIO_ENABLE_EP_IN    1
#define CFG_TUD_AUDIO_ENABLE_EP_OUT   1
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP 1
#define CFG_TUD_AUDIO_ENABLE_INTERRUPT_EP 0
#define CFG_TUD_AUDIO_EP_IN_FLOW_CONTROL 1
#define CFG_TUD_AUDIO_CTRL_BUF_SZ     64

/* A full-speed 48 kHz stereo endpoint must allow a possible 49-frame packet:
 * 49 frames * 2 channels * 2 bytes/sample = 196 bytes. */
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX       196
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ    512
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX        0
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ     0
#define CFG_TUD_AUDIO_FUNC_2_EP_OUT_SZ_MAX       0
#define CFG_TUD_AUDIO_FUNC_2_EP_OUT_SW_BUF_SZ    0
#define CFG_TUD_AUDIO_FUNC_2_EP_IN_SZ_MAX        196
#define CFG_TUD_AUDIO_FUNC_2_EP_IN_SW_BUF_SZ     512

/* The F446 OTG FS controller uses the DWC2 slave-mode driver, not USB DMA. */
#define CFG_TUD_DWC2_DMA_ENABLE      0
#define CFG_TUD_DWC2_SLAVE_ENABLE    1

#endif /* INC_TUSB_CONFIG_H_ */
