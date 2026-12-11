# I2S-ADC

DIY audio interface for one 6.35mm mono instrument jack (unity gain) and one microphone XLR (NO PHANTOM POWER) with 31.8dB gain in hardware, with one 6.35mm stereo line-level **and** headphone (combined) output! All runs on an STM32F446VET6 microcontroller and a TAC5242 audio codec (ADC + DAC). Software permitting, can also function as a rudimentary guitar effects pedal using DSP (e.g. DaisyDSP) on the STM32.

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

#### STM32F446VET6:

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

### CAD: (case etc) https://cad.onshape.com/documents/c369caa7cd2862a9b1a5d369/w/54f028640dd34e570713c844/e/c3c091b3bab49bfe736dab48

### AI declaration:

AI such as ChatGPT and Claude was used in the development of this system, such as through research, understanding content and primarily coding. All designs are my own. 
