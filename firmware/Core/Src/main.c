// includes
#include "main.h"
#include "audio_stream.h"
#include "stm32f446xx.h"
#include "stm32f4xx_hal_gpio.h"
#include "tusb.h"

// define opa1622 ENA pin as PC5
#define OPA1622_ENA_GPIO_Port GPIOC
#define OPA1622_ENA_Pin GPIO_PIN_5

// define 3x volume pins PA5, PA6, PA7
#define VOL_POT_PORT GPIOA
#define XLR_IN_VOL_Pin GPIO_PIN_5
#define LINE_IN_VOL_Pin GPIO_PIN_6
#define OUT_VOL_Pin GPIO_PIN_7

// define white and red LED pins 
#define LED_PORT GPIOB
#define LED_RED_Pin GPIO_PIN_8
#define LED_WHITE_Pin GPIO_PIN_9

// ADC HAL driver struct initialisations
ADC_HandleTypeDef hadc1;

#define ADC_AVERAGE_SAMPLES 8U

typedef struct {
  uint32_t sum;
  uint16_t samples[ADC_AVERAGE_SAMPLES];
  uint8_t index;
  uint8_t count;
  uint16_t average;
} AdcMovingAverage;

AdcMovingAverage xlr_volume_filter;
AdcMovingAverage line_volume_filter;
AdcMovingAverage out_volume_filter;

// SAI1 (I2S) HAL driver struct initialisations 
SAI_HandleTypeDef hsai_BlockA1;
SAI_HandleTypeDef hsai_BlockB1;
DMA_HandleTypeDef hdma_sai1_a;
DMA_HandleTypeDef hdma_sai1_b;

// initialisation/config definitions
void SystemClock_Config(void);
void PeriphCommonClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_SAI1_Init(void);
static void MX_USB_OTG_FS_Init(void);
static void MX_ADC1_Init(void);
static uint8_t ReadAdcChannels(uint16_t values[3]);
static uint16_t UpdateAdcMovingAverage(AdcMovingAverage *filter,
                                       uint16_t new_sample);

// code that runs!!!
int main(void) {
  // set USB_OTG TinyUSB to device and FS (full speed) 
  const tusb_rhport_init_t usb_init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
  
  // initialise HAL driver
  HAL_Init();

  // configure system clock
  SystemClock_Config();

  // configure peripheral common clocks
  PeriphCommonClock_Config();

  // initialise all configured peripherals
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_SAI1_Init();
  MX_USB_OTG_FS_Init();
  MX_ADC1_Init();

  // turn ON white enabled/boot light
  HAL_GPIO_WritePin(LED_PORT, LED_WHITE_Pin, GPIO_PIN_SET);

  // delay 10ms (blocking), allows I2S, etc, to settle
  HAL_Delay(10U);

  // start both SAI blocks, clear buffer, then wait for USB playback ring to fill
  if (AudioStream_Start(&hsai_BlockA1, &hsai_BlockB1) != HAL_OK) {
    Error_Handler();
  }

  // wait 10ms for ^^^ to stabilise, then enable opa1622
  HAL_Delay(10U);
  HAL_GPIO_WritePin(OPA1622_ENA_GPIO_Port, OPA1622_ENA_Pin, GPIO_PIN_SET);

  // initialise TinyUSB, after local audio hardware has settled
  if (tusb_init(0U, &usb_init) == false) {
    Error_Handler();
  }

  /*-----------------------------------------------------------------------
  MAIN INFINITE LOOP:
  -----------------------------------------------------------------------*/
  while (1) {
    tud_task();
    AudioStream_Task();

    static uint32_t last_adc_read_ms;
    uint32_t now_ms = HAL_GetTick();

    if ((now_ms - last_adc_read_ms) >= 30U) {
      last_adc_read_ms = now_ms;

      uint16_t adc_values[3];
      if (ReadAdcChannels(adc_values)) {
        xlr_volume_filter.average =
            UpdateAdcMovingAverage(&xlr_volume_filter,
                                   adc_values[0]);
        line_volume_filter.average =
            UpdateAdcMovingAverage(&line_volume_filter,
                                   adc_values[1]);
        out_volume_filter.average =
            UpdateAdcMovingAverage(&out_volume_filter,
                                   adc_values[2]);
        AudioStream_SetVolumes(xlr_volume_filter.average,
                               line_volume_filter.average,
                               out_volume_filter.average);
      }
    }
  }
}

// system clock config set (from STM32CubeMX interactive setup)
void SystemClock_Config(void) {
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
   */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** initialises the RCC Oscillators according to the specified parameters
   * in the RCC_OscInitTypeDef structure.
   */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
    Error_Handler();
  }

  /** initialises the CPU, AHB and APB buses clocks
   */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK) {
    Error_Handler();
  }
}

// peripherals common clock config set (from STM32CubeMX interactive setup)
void PeriphCommonClock_Config(void) {
  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};

  // initialises the peripherals clock
  PeriphClkInitStruct.PeriphClockSelection =
      RCC_PERIPHCLK_SAI1 | RCC_PERIPHCLK_CLK48;
  PeriphClkInitStruct.Clk48ClockSelection = RCC_CLK48CLKSOURCE_PLLQ;
  PeriphClkInitStruct.PLLI2S.PLLI2SN = 192;
  PeriphClkInitStruct.PLLI2S.PLLI2SP = RCC_PLLI2SP_DIV2;
  PeriphClkInitStruct.PLLI2S.PLLI2SM = 5;
  PeriphClkInitStruct.PLLI2S.PLLI2SR = 2;
  PeriphClkInitStruct.PLLI2S.PLLI2SQ = 5;
  // The register stores DIVQ - 1: a value of 4 divides PLLI2S_Q by 5.
  PeriphClkInitStruct.PLLI2SDivQ = 4;
  PeriphClkInitStruct.Sai1ClockSelection = RCC_SAI1CLKSOURCE_PLLI2S;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK) {
    Error_Handler();
  }
}

// ADC1 initialisation
static void MX_ADC1_Init(void) {

  ADC_ChannelConfTypeDef sConfig = {0};

  // global ADC config
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = ENABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 3;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK) {
    Error_Handler();
  }

  sConfig.Channel = ADC_CHANNEL_5;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_480CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
    Error_Handler();
  }

  sConfig.Channel = ADC_CHANNEL_6;
  sConfig.Rank = 2;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
    Error_Handler();
  }

  sConfig.Channel = ADC_CHANNEL_7;
  sConfig.Rank = 3;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
    Error_Handler();
  }
}

// poll and record analog value of each volume knob, updated from while(1){} every 30ms
static uint8_t ReadAdcChannels(uint16_t values[3]) {
  if (HAL_ADC_Start(&hadc1) != HAL_OK) {
    HAL_ADC_Stop(&hadc1);
    return 0U;
  }

  for (uint8_t rank = 0U; rank < 3U; rank++) {
    if (HAL_ADC_PollForConversion(&hadc1, 10U) != HAL_OK) {
      HAL_ADC_Stop(&hadc1);
      return 0U;
    }

    values[rank] = (uint16_t)HAL_ADC_GetValue(&hadc1);
  }

  HAL_ADC_Stop(&hadc1);
  return 1U;
}

// update moving average of 8 samples for each volume knob, updated from while(1){} every 30ms
static uint16_t UpdateAdcMovingAverage(AdcMovingAverage *filter, uint16_t new_sample) {
  if (filter->count < ADC_AVERAGE_SAMPLES) {
    filter->samples[filter->index] = new_sample;
    filter->sum += new_sample;
    filter->count++;

    filter->index =
        (uint8_t)((filter->index + 1U) % ADC_AVERAGE_SAMPLES);

    filter->average =
        (uint16_t)(filter->sum / (uint32_t)filter->count);
  } else {
    filter->sum -= filter->samples[filter->index];
    filter->samples[filter->index] = new_sample;
    filter->sum += new_sample;

    filter->index =
        (uint8_t)((filter->index + 1U) % ADC_AVERAGE_SAMPLES);

    filter->average =
        (uint16_t)(filter->sum / ADC_AVERAGE_SAMPLES);
  }

  return filter->average;
}

// SAI1 initialisation
static void MX_SAI1_Init(void) {

  /* USER CODE BEGIN SAI1_Init 0 */

  /* USER CODE END SAI1_Init 0 */

  /* USER CODE BEGIN SAI1_Init 1 */

  /* USER CODE END SAI1_Init 1 */
  hsai_BlockA1.Instance = SAI1_Block_A;
  hsai_BlockA1.Init.Protocol = SAI_FREE_PROTOCOL;
  hsai_BlockA1.Init.AudioMode = SAI_MODEMASTER_TX;
  hsai_BlockA1.Init.DataSize = SAI_DATASIZE_32;
  hsai_BlockA1.Init.FirstBit = SAI_FIRSTBIT_MSB;
  /* For a transmitter, HAL maps FALLINGEDGE to CKSTR=1 as required by the
   * codec. */
  hsai_BlockA1.Init.ClockStrobing = SAI_CLOCKSTROBING_FALLINGEDGE;
  hsai_BlockA1.Init.Synchro = SAI_ASYNCHRONOUS;
  hsai_BlockA1.Init.OutputDrive = SAI_OUTPUTDRIVE_DISABLE;
  hsai_BlockA1.Init.NoDivider = SAI_MASTERDIVIDER_ENABLE;
  hsai_BlockA1.Init.FIFOThreshold = SAI_FIFOTHRESHOLD_EMPTY;
  hsai_BlockA1.Init.ClockSource = SAI_CLKSOURCE_NA;
  hsai_BlockA1.Init.AudioFrequency = SAI_AUDIO_FREQUENCY_48K;
  hsai_BlockA1.Init.SynchroExt = SAI_SYNCEXT_DISABLE;
  hsai_BlockA1.Init.MonoStereoMode = SAI_STEREOMODE;
  hsai_BlockA1.Init.CompandingMode = SAI_NOCOMPANDING;
  hsai_BlockA1.Init.TriState = SAI_OUTPUT_NOTRELEASED;
  hsai_BlockA1.FrameInit.FrameLength = 64;
  hsai_BlockA1.FrameInit.ActiveFrameLength = 32;
  hsai_BlockA1.FrameInit.FSDefinition = SAI_FS_STARTFRAME;
  hsai_BlockA1.FrameInit.FSPolarity = SAI_FS_ACTIVE_LOW;
  hsai_BlockA1.FrameInit.FSOffset = SAI_FS_BEFOREFIRSTBIT;
  hsai_BlockA1.SlotInit.FirstBitOffset = 0;
  hsai_BlockA1.SlotInit.SlotSize = SAI_SLOTSIZE_32B;
  hsai_BlockA1.SlotInit.SlotNumber = 2;
  hsai_BlockA1.SlotInit.SlotActive = 0x00000003;
  if (HAL_SAI_Init(&hsai_BlockA1) != HAL_OK) {
    Error_Handler();
  }
  hsai_BlockB1.Instance = SAI1_Block_B;
  hsai_BlockB1.Init.Protocol = SAI_FREE_PROTOCOL;
  hsai_BlockB1.Init.AudioMode = SAI_MODESLAVE_RX;
  hsai_BlockB1.Init.DataSize = SAI_DATASIZE_32;
  /* The HAL computes a divider even for slave blocks; keep it nonzero. */
  hsai_BlockB1.Init.AudioFrequency = SAI_AUDIO_FREQUENCY_48K;
  hsai_BlockB1.Init.FirstBit = SAI_FIRSTBIT_MSB;
  /* For a receiver, HAL maps RISINGEDGE to CKSTR=1 as required by the codec. */
  hsai_BlockB1.Init.ClockStrobing = SAI_CLOCKSTROBING_RISINGEDGE;
  hsai_BlockB1.Init.Synchro = SAI_SYNCHRONOUS;
  hsai_BlockB1.Init.OutputDrive = SAI_OUTPUTDRIVE_DISABLE;
  hsai_BlockB1.Init.NoDivider = SAI_MASTERDIVIDER_ENABLE;
  hsai_BlockB1.Init.FIFOThreshold = SAI_FIFOTHRESHOLD_EMPTY;
  hsai_BlockB1.Init.SynchroExt = SAI_SYNCEXT_DISABLE;
  hsai_BlockB1.Init.MonoStereoMode = SAI_STEREOMODE;
  hsai_BlockB1.Init.CompandingMode = SAI_NOCOMPANDING;
  hsai_BlockB1.Init.TriState = SAI_OUTPUT_NOTRELEASED;
  hsai_BlockB1.FrameInit.FrameLength = 64;
  hsai_BlockB1.FrameInit.ActiveFrameLength = 32;
  hsai_BlockB1.FrameInit.FSDefinition = SAI_FS_STARTFRAME;
  hsai_BlockB1.FrameInit.FSPolarity = SAI_FS_ACTIVE_LOW;
  hsai_BlockB1.FrameInit.FSOffset = SAI_FS_BEFOREFIRSTBIT;
  hsai_BlockB1.SlotInit.FirstBitOffset = 0;
  hsai_BlockB1.SlotInit.SlotSize = SAI_SLOTSIZE_32B;
  hsai_BlockB1.SlotInit.SlotNumber = 2;
  hsai_BlockB1.SlotInit.SlotActive = 0x00000003;
  if (HAL_SAI_Init(&hsai_BlockB1) != HAL_OK) {
    Error_Handler();
  }
  /* USER CODE BEGIN SAI1_Init 2 */

  /* USER CODE END SAI1_Init 2 */
}

// initialise the pins and clock used by TinyUSB's OTG FS DWC2 driver.
static void MX_USB_OTG_FS_Init(void) {
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_USB_OTG_FS_CLK_ENABLE();

  GPIO_InitStruct.Pin = GPIO_PIN_11 | GPIO_PIN_12;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF10_OTG_FS;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*
   * TinyUSB's DWC2 driver owns OTG FS register setup and IRQ dispatch. Set
   * priority here; tud_init() enables the interrupt when the stack is ready.
   */
  HAL_NVIC_SetPriority(OTG_FS_IRQn, 5, 0);
}

// enable DMA controller clock + interupts
static void MX_DMA_Init(void) {

  /* DMA controller clock enable */
  __HAL_RCC_DMA2_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA2_Stream1_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream1_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream1_IRQn);
  /* DMA2_Stream5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream5_IRQn);
}

// GPIO initialisation
static void MX_GPIO_Init(void) {
  // creates struct and clears all fields to 0
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  // GPIO ports clock enable
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  // preset OPA1622_ENA_Pin (PC5) low BEFORE setting config, prevents accidental 'high'
  HAL_GPIO_WritePin(OPA1622_ENA_GPIO_Port, OPA1622_ENA_Pin, GPIO_PIN_RESET);

  // PA2, PA3: STLINK UART connector 
  GPIO_InitStruct.Pin = GPIO_PIN_2 | GPIO_PIN_3;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  // PC5: ENA pin for OPA1622, high = enabled
  GPIO_InitStruct.Pin = OPA1622_ENA_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(OPA1622_ENA_GPIO_Port, &GPIO_InitStruct);

  // PB2: BOOT1 pin, not used
  GPIO_InitStruct.Pin = GPIO_PIN_2;
  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  // PE7, PE8: UART5, general digital GPIO 
  GPIO_InitStruct.Pin = GPIO_PIN_7 | GPIO_PIN_8;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF8_UART5;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  // PD12, PD13: FMPI2C1, general digital GPIO
  GPIO_InitStruct.Pin = GPIO_PIN_12 | GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF4_FMPI2C1;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  // PA5, PA6, PA7: analog volume inputs from potentiometers 
  GPIO_InitStruct.Pin = XLR_IN_VOL_Pin | LINE_IN_VOL_Pin | OUT_VOL_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(VOL_POT_PORT, &GPIO_InitStruct);

  // PB8, PB9: red/white LED pins
  GPIO_InitStruct.Pin = LED_WHITE_Pin | LED_RED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LED_PORT, &GPIO_InitStruct);
}

// function for errors (when they occur)
void Error_Handler(void) {
  // turn ON red ERROR light
  HAL_GPIO_WritePin(LED_PORT, LED_RED_Pin, GPIO_PIN_SET);

  // error handler:
  __disable_irq();
  while (1) {
  }
}
