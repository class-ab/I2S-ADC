# I2S-ADC

DIY audio interface for one 6.35mm mono instrument jack (unity gain) and one microphone XLR (NO PHANTOM POWER) with 31.8dB gain in hardware, with one 6.35mm stereo line-level **and** headphone (combined) output! All runs on an STM32F446VCT6 microcontroller and a TAC5242 audio codec (ADC + DAC). Software permitting, can also function as a rudimentary guitar effects pedal using DSP (e.g. DaisyDSP) on the STM32.

BOM + HARDWARE STUFF is at the bottom btw.

# TO DO BEFORE ORDERING:

(got antsy and submitted design review, forgetting i needed to do this stuff)

- round corners of PCB
- submit to claude/gpt/etc for a full design review to catch any errors (hopefully)

![e](documentation/media/top_view_back.png)

![e](documentation/media/top_view_front.png)

# Hardware:

#### XLR signal path:

- NC3FAAH2 XLR input jack with ESD protection from D1 and D2

- AC coupling and DC bias (VREF = 2.5V due to 5V power supply) with C46-48 and R13, R14, mild noise reductions from FB1 and FB2

- Differentially buffered through OPA1612 with 31.8dB of gain set permanently through R15-17

- AC coupled output through C44 and C45, 10uF film caps with a high-pass filter at ~2Hz (ish, I think)

- Designed for SM58 mics (or equivalent), NO PHANTOM POWER!!!!

![e](documentation/media/XLR_input.png)

#### Line level signal path:

- PJ-611 6.35mm stereo input jack (in mono mode) with AC coupling and DC bias from R5, R9 and C38

- Buffered through TLV9152 'A' in unity gain, non-inverting

- Single ended signal converted to differential in THS4521 in unity gain, produces a differential output best suited for the TAC5242's ADC

- VREF generated from the other TLV9152, 'B', literally just buffers the R7-8 equal voltage divider from the 5V supply

- Differential output from THS4521 is AC coupled to the TAC5242 through C40 and C41, same as the XLR signal path

- Designed for guitar inputs (explains R9's super high impedance, as a passive guitar would also have a similar impedance, easily overwhelmed by an op-amp input buffer)

![e](documentation/media/line_input.png)![e](documentation/media/schem_inputs.png)

#### Power:

- USB-C VBUS '5V' power input from computer/laptop
  
  - BUT MAY BE NOISY *AND* NOT ACTUALLY 5V!!!

- Solution: boost to 5.5V using a TPS63070 adjustable voltage buck/boost converter. Is labelled 6V output, but it is actually 5.5V, but KiCad doesn't have a 5.5V power label

- Then, 5V for the audio stages and 3.3V for the digital stages (including the ADC/DAC) are generated through low noise LDL1117 LDOs, both from the 5.5V power

- Large amounts of decoupling capacitors on all components exactly as the datasheet specifies

- Potentially unsure if this (^^^) setup will even work, or may have terrible noise and be completely useless

- Additionally, the USB spec says VBUS should have no more than 10uF of capacitance, but I have a decent bit more than that. BUT, I believe that because these capacitors are running at such low voltages, they should not conduct as effectively as they should, so the actual capacitance should be much lower...

- Extensive VBUS noise mitigation attempts, seen through C28, C51-55, FB3, D3 (ESD technically) and R23. May not work at all! Remains to be seen and tested!!! (P.S. ignore the USB-C 3D model alignment, I fixed it AFTER taking the images, and so I don't wanna have to go back and update them all :sob:)

![e](documentation/media/power.png)![e](documentation/media/schem_power.png)

#### TAC5242 (audio codec IC):

- 3.3V power from the LDL1117

- Has 4 analogue inputs and 4 analogue outputs

- All configuration pins MD0 to MD5 are pulled to GND, so that the IC is configured into:
  
  - 2 channel differential AC coupled input in target mode I2S
  
  - 2 channel differential line output (implied DC coupled)

- Runs at 48kHz, 16bit input and output (set by STM32)

![e](documentation/media/schem_TAC5242.png)

#### STM32F446VCT6:

- 3.3V power from the LDL1117

- Receives and transmits 48kHz, 16bit I2S digital audio to the TAC5242 using BCLK, FSYNC, DOUT and DIN using SAI1 (STM32 peripheral)

- Runs on an HSE (high speed external) 8MHz crystal oscillator using OSC_IN and OSC_out
  
  - Allows for 168MHz internal clock (180MHz max typical) and 48MHz USB_OTG_FS clock

- BOOT0 and NRST connected to two pushbuttons, allowing to select to program from USB serial (v.s. normally) and to reset

- Typically programmed using the 14pin SWD connector using STLink 

- 2x LEDs (red and white) for visual feedback

- 7x external GPIO broken out for future use, e.g. footswitches, potentiometers, etc

![e](documentation/media/STM32.png)

#### Stereo headphone/line output:

- PJ-611 6.35mm stereo input jack, in proper stereo, but can be used with mono outputs set in software (e.g. guitar pedal)

- Receives stereo differential DC coupled analogue audio from the TAC5242, impedance set to 10K through R25-28

- Differentially buffered and amplified (current, not voltage) through an OPA1622 headphone amplifier

- Outputs single ended DC biased Left and Right channel, subtracted back to 0V (GND) through R33-38 and C60-61

![e](documentation/media/line_output.png)

![e](documentation/media/schem_outputs.png)

### BOM:

| Item                                                                                | Description                  | Link                                                                      | Vendor | Price (USD) | Quantity | Price x Quantity (USD) |
| ----------------------------------------------------------------------------------- | ---------------------------- | ------------------------------------------------------------------------- | ------ | ----------- | -------- | ---------------------- |
| PCB fab (5 boards)                                                                  | PCB price                    | https://jlcpcb.com/                                                       | JLCPCB | $5.74       | 5        | $28.70                 |
| PCB assembly                                                                        | Assembly NOT INC. COMPONENTS | https://jlcpcb.com/                                                       | JLCPCB | $123.09     | 1        | $123.09                |
| Shipping                                                                            | Est. shipping cost           |                                                                           | JLCPCB | $20.00      | 1        | $20.00                 |
| C1,C2                                                                               | 12pF                         | https://jlcpcb.com/partdetail/YAGEO-CC0603FRNPO9BN120/C519482             | JLCPCB | $0.01       | 20       | $0.27                  |
| C10,C11,C19,C20,C21,<br/>C3,C32,C39,C4,C42,<br/>C49,C5,C50,C51,C52,<br/>C6,C7,C8,C9 | 100nF                        | https://jlcpcb.com/partdetail/YAGEO-CC0603KRX7R9BB104/C14663              | JLCPCB | $0.01       | 38       | $0.19                  |
| C12,C13,C17,C25,C26                                                                 | 1uF                          | https://jlcpcb.com/partdetail/16531-CL10A105KB8NNNC/C15849                | JLCPCB | $0.01       | 10       | $0.09                  |
| C14,C15                                                                             | 2.2uF                        | https://jlcpcb.com/partdetail/24366-CL10A225KO8NNNC/C23630                | JLCPCB | $0.01       | 4        | $0.03                  |
| C16,C18,C27,C54                                                                     | 4.7uF                        | https://jlcpcb.com/partdetail/20375-CL10A475KO8NNNC/C19666                | JLCPCB | $0.01       | 8        | $0.11                  |
| C22,C23,C24,C30,C31,<br/>C36,C37,C43,C56                                            | 10uF                         | https://jlcpcb.com/partdetail/97651-CL10A106MA8NRNC/C96446                | JLCPCB | $0.03       | 18       | $0.50                  |
| C28,C53                                                                             | 10nF                         | https://jlcpcb.com/partdetail/2062-CL21B103KBANNNC/C1710                  | JLCPCB | $0.01       | 4        | $0.03                  |
| C29                                                                                 | 10uF                         | https://jlcpcb.com/partdetail/16532-CL21A106KAYNNNE/C15850                | JLCPCB | $0.02       | 2        | $0.04                  |
| C33,C34                                                                             | 22uF                         | https://jlcpcb.com/partdetail/46786-CL21A226MAQNNNE/C45783                | JLCPCB | $0.07       | 4        | $0.29                  |
| C35                                                                                 | 100nF                        | https://jlcpcb.com/partdetail/1877-CL05B104KO5NNNC/C1525                  | JLCPCB | $0.00       | 2        | $0.00                  |
| C38                                                                                 | 47nF                         | https://jlcpcb.com/partdetail/MurataElectronics-GRM31M5C1H473JA01L/C21812 | JLCPCB | $0.17       | 5        | $0.87                  |
| C40,C41,C44,C45                                                                     | 10uF                         | https://jlcpcb.com/partdetail/KYET-MEB106K2A1501/C49215602                | JLCPCB | $1.07       | 8        | $8.56                  |
| C46,C47                                                                             | 100pF                        | https://jlcpcb.com/partdetail/546277-GCM1885C2A101FA16D/C527967           | JLCPCB | $0.14       | 8        | $1.10                  |
| C48                                                                                 | 1nF                          | https://jlcpcb.com/partdetail/YAGEO-CC0603FRNPO9BN102/C309468             | JLCPCB | $0.01       | 20       | $0.27                  |
| C55                                                                                 | 2.2uF                        | https://jlcpcb.com/partdetail/350246-CL21A225KBQNNNE/C377773              | JLCPCB | $0.03       | 2        | $0.06                  |
| C57,C58,C59,C60                                                                     | 82pF                         | https://jlcpcb.com/partdetail/YAGEO-CC0805FRNPO9BN820/C527189             | JLCPCB | $0.04       | 20       | $0.71                  |
| C61,C62                                                                             | 470uF                        | https://jlcpcb.com/partdetail/FOLLON-EFVL016ADA471M06B0/C53433360         | JLCPCB | $0.10       | 4        | $0.42                  |
| D1,D2                                                                               | DCE3315D5                    | https://jlcpcb.com/partdetail/DongChen-DCE3315D5/C55127436                | JLCPCB | $0.03       | 4        | $0.12                  |
| D3                                                                                  | ESD5Z5.0T1G                  | https://jlcpcb.com/partdetail/onsemi-ESD5Z50T1G/C82044                    | JLCPCB | $0.03       | 6        | $0.20                  |
| D4                                                                                  | PESD3V3L2BT                  | https://jlcpcb.com/partdetail/GOODWORK-PESD3V3L2BT/C28310456              | JLCPCB | $0.03       | 6        | $0.20                  |
| D5                                                                                  | WHITE_LED                    | https://jlcpcb.com/partdetail/Hubei_KENTOElec-KT0603W/C2290               | JLCPCB | $0.01       | 2        | $0.02                  |
| D6                                                                                  | RED_LED                      | https://jlcpcb.com/partdetail/Hubei_KENTOElec-KT0603R/C2286               | JLCPCB | $0.01       | 2        | $0.02                  |
| FB1,FB2                                                                             | 0.3m                         | https://jlcpcb.com/partdetail/Sunlord-GZ2012D601TF/C1017                  | JLCPCB | $0.01       | 4        | $0.06                  |
| FB3                                                                                 | BLM18PG221SN1D               | https://jlcpcb.com/partdetail/MurataElectronics-BLM18PG221SN1D/C80165     | JLCPCB | $0.02       | 20       | $0.30                  |
| J1,J5                                                                               | PJ-611                       | https://jlcpcb.com/partdetail/HOOYA-PJ611/C309278                         | JLCPCB | $0.44       | 4        | $1.75                  |
| J2                                                                                  | 105450-0101                  | https://jlcpcb.com/partdetail/MOLEX-1054500101/C134092                    | JLCPCB | $0.83       | 2        | $1.65                  |
| J3                                                                                  | FTSH-107-01-L-DV-K           | https://jlcpcb.com/partdetail/Samtec-FTSH_107_01_L_DVK/C5307809           | JLCPCB | $3.69       | 2        | $7.38                  |
| J4                                                                                  | NC3FAAH2                     | https://jlcpcb.com/partdetail/Neutrik-NC3FAAH2/C368522                    | JLCPCB | $1.71       | 2        | $3.41                  |
| L1                                                                                  | XFL4020-152MEC               | https://jlcpcb.com/partdetail/Coilcraft-XFL4020152MEC/C3033018            | JLCPCB | $2.54       | 2        | $5.08                  |
| R1                                                                                  | 300k                         | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD07300KL/C705762              | JLCPCB | $0.03       | 20       | $0.61                  |
| R2                                                                                  | 51k                          | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD0751KL/C861458               | JLCPCB | $0.02       | 20       | $0.50                  |
| R4,R7,R8                                                                            | 100k                         | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD07100KL/C122538              | JLCPCB | $0.02       | 20       | $0.40                  |
| R9                                                                                  | 1M                           | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD071ML/C326730                | JLCPCB | $0.03       | 20       | $0.64                  |
| R10,R11,R12,R6                                                                      | 4.99k                        | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD074K99L/C723532              | JLCPCB | $0.03       | 20       | $0.69                  |
| R13,R14                                                                             | 2k                           | https://jlcpcb.com/partdetail/3448513-TC0325B2001T5F/C2989090             | JLCPCB | $0.02       | 20       | $0.49                  |
| R15                                                                                 | 64.9                         | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD0764R9L/C861511              | JLCPCB | $0.03       | 20       | $0.55                  |
| R16,R17,R22                                                                         | 1k                           | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD071KL/C110776                | JLCPCB | $0.03       | 20       | $0.56                  |
| R18,R19,R24                                                                         | 5.1k                         | https://jlcpcb.com/partdetail/23913-0603WAF5101T5E/C23186                 | JLCPCB | $0.00       | 6        | $0.01                  |
| R20,R21,R25,R26,<br/>R27,R28,R3,R5                                                  | 10k                          | https://jlcpcb.com/partdetail/YAGEO-RT0603BRD0710KL/C95204                | JLCPCB | $0.02       | 26       | $0.61                  |
| R23                                                                                 | 390m                         | https://jlcpcb.com/partdetail/25926-0603WAF390LT5E/C25183                 | JLCPCB | $0.00       | 20       | $0.08                  |
| R29,R30,R31,R32                                                                     | 4.02k                        | https://jlcpcb.com/partdetail/PANASONIC-ERA3AEB4021V/C491130              | JLCPCB | $0.08       | 12       | $0.93                  |
| R33,R34,R35,R36                                                                     | 470                          | https://jlcpcb.com/partdetail/23906-0603WAF4700T5E/C23179                 | JLCPCB | $0.00       | 8        | $0.02                  |
| R37,R38                                                                             | 10                           | https://jlcpcb.com/partdetail/18591-1206W4F100JT5E/C17903                 | JLCPCB | $0.01       | 4        | $0.02                  |
| R39                                                                                 | 33                           | https://jlcpcb.com/partdetail/23867-0603WAF330JT5E/C23140                 | JLCPCB | $0.00       | 2        | $0.00                  |
| R40                                                                                 | 75                           | https://jlcpcb.com/partdetail/4682-0603WAF750JT5E/C4275                   | JLCPCB | $0.00       | 2        | $0.00                  |
| SW1,SW2                                                                             | TS-1088-AR02016              | https://jlcpcb.com/partdetail/XUNPU-TS_1088AR02016/C720477                | JLCPCB | $0.05       | 4        | $0.20                  |
| U1                                                                                  | STM32F446VCT6                | https://jlcpcb.com/partdetail/STMicroelectronics-STM32F446VCT6/C2827817   | JLCPCB | $6.90       | 2        | $13.80                 |
| U2                                                                                  | TAC5242IRGER                 | https://jlcpcb.com/partdetail/TexasInstruments-TAC5242IRGER/C47122155     | JLCPCB | $9.56       | 2        | $19.12                 |
| U3                                                                                  | TLV9152IDR                   | https://jlcpcb.com/partdetail/TexasInstruments-TLV9152IDR/C882649         | JLCPCB | $1.30       | 2        | $2.60                  |
| U4                                                                                  | LDL1117S33R                  | https://jlcpcb.com/partdetail/STMicroelectronics-LDL1117S33R/C435835      | JLCPCB | $0.64       | 2        | $1.28                  |
| U5                                                                                  | THS4521IDGKR                 | https://jlcpcb.com/partdetail/TexasInstruments-THS4521IDGKR/C170157       | JLCPCB | $1.26       | 2        | $2.53                  |
| U6                                                                                  | LDL1117S50R                  | https://jlcpcb.com/partdetail/STMicroelectronics-LDL1117S50R/C970558      | JLCPCB | $0.29       | 2        | $0.58                  |
| U7                                                                                  | TPS63070RNMR                 | https://jlcpcb.com/partdetail/TexasInstruments-TPS63070RNMR/C109322       | JLCPCB | $1.17       | 2        | $2.33                  |
| U8                                                                                  | OPA1612AIDR                  | https://jlcpcb.com/partdetail/TexasInstruments-OPA1612AIDR/C94590         | JLCPCB | $1.22       | 2        | $2.43                  |
| U9                                                                                  | USBLC6-2SC6                  | https://jlcpcb.com/partdetail/STMicroelectronics-USBLC62SC6/C7519         | JLCPCB | $0.16       | 5        | $0.81                  |
| U10                                                                                 | OPA1622                      | https://jlcpcb.com/partdetail/TexasInstruments-OPA1622IDRCR/C2876559      | JLCPCB | $2.98       | 2        | $5.95                  |
| Y1                                                                                  | CF4008M00012001              | https://jlcpcb.com/partdetail/huaxindianzi-CF4008M00012001/C7294546       | JLCPCB | $0.17       | 5        | $0.83                  |
|                                                                                     |                              |                                                                           |        |             | TOTAL    | $264.12                |

### CAD: (case etc) https://cad.onshape.com/documents/c369caa7cd2862a9b1a5d369/w/54f028640dd34e570713c844/e/c3c091b3bab49bfe736dab48

### AI declaration:

AI such as ChatGPT and Claude was used in the development of this system, such as through research, understanding content and primarily coding. All designs are my own. 
