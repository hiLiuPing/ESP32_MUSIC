#include "ST73XX_UI.h"
#include "ST7305_2p9_BW_DisplayDriver.h"
#include "bsp/st7305_mono1.h"
#include <stdlib.h>

#define ABS_DIFF(x, y) (((x) > (y))? ((x) - (y)) : ((y) - (x)))
#define ST7305_MONO_THRESHOLD 128U

ST7305_2p9_BW_DisplayDriver::ST7305_2p9_BW_DisplayDriver(int dcPin, int resPin, int csPin, int sclkPin, int sdinPin, SPIClass& spi) : 
    DC_PIN(dcPin), RES_PIN(resPin), CS_PIN(csPin), SCLK_PIN(sclkPin), SDIN_PIN(sdinPin),
    LCD_WIDTH(168), LCD_HIGH(384),
    ST73XX_UI(168, 384),
    // 168/4=42 一行共42个byte的数据，上下两行共用一行的数据，所以总行数需要除2
    // 384/2=192 所以共192行，一行42个byte数据，共192*42=8064byte
    LCD_DATA_WIDTH(42), LCD_DATA_HIGH(192), DISPLAY_BUFFER_LENGTH(8064),
    spiRef(spi)
{
    display_buffer = new uint8_t[DISPLAY_BUFFER_LENGTH];
    // delete[] display_buffer;

    // 像素数据结构为：
    // P1 P3 P5 P7
    // P2 P5 P6 P8

    // P0 P2 P4 P6
    // P1 P3 P5 P7

    // 对应一个byte数据的：
    // BIT7 BIT5 BIT3 BIT1
    // BIT6 BIT4 BIT2 BIT0
}

ST7305_2p9_BW_DisplayDriver::~ST7305_2p9_BW_DisplayDriver() {
    delete[] display_buffer;
}

void ST7305_2p9_BW_DisplayDriver::initialize() {
    pinMode(DC_PIN, OUTPUT);
    pinMode(RES_PIN, OUTPUT);
    pinMode(CS_PIN, OUTPUT);

    digitalWrite(RES_PIN, HIGH);

    spiRef.setFrequency(40000000);
    spiRef.begin(SCLK_PIN, -1, SDIN_PIN, -1);

    Initial_ST7305();
    fill(0x00);
}

void ST7305_2p9_BW_DisplayDriver::fill(uint8_t data) {
    memset(display_buffer, data, DISPLAY_BUFFER_LENGTH);
    Serial.printf("fill data = 0x%x\n", data);
}

void ST7305_2p9_BW_DisplayDriver::clearDisplay() {
    memset(display_buffer, 0x00, DISPLAY_BUFFER_LENGTH);
}

void ST7305_2p9_BW_DisplayDriver::writePackedPoint(uint16_t x, uint16_t y,
                                                   bool enabled) {
    const uint16_t byte_index = (y / 2U) * LCD_DATA_WIDTH + (x / 4U);
    const uint8_t bit = 7U - static_cast<uint8_t>((x % 4U) * 2U + (y % 2U));
    if (enabled) {
        display_buffer[byte_index] |= static_cast<uint8_t>(1U << bit);
    } else {
        display_buffer[byte_index] &= static_cast<uint8_t>(~(1U << bit));
    }
}

void ST7305_2p9_BW_DisplayDriver::blitRgb565(int16_t x, int16_t y,
                                             int16_t width, int16_t height,
                                             const uint16_t *pixels) {
    static constexpr uint8_t bayer4x4[16] = {
        0, 8, 2, 10,
        12, 4, 14, 6,
        3, 11, 1, 9,
        15, 7, 13, 5,
    };
    if ((pixels == nullptr) || (width <= 0) || (height <= 0)) {
        return;
    }

    for (int16_t row = 0; row < height; ++row) {
        const int16_t logical_y = y + row;
        if ((logical_y < 0) || (logical_y >= 168)) {
            continue;
        }
        for (int16_t column = 0; column < width; ++column) {
            const int16_t logical_x = x + column;
            if ((logical_x < 0) || (logical_x >= 384)) {
                continue;
            }

            const uint16_t color = pixels[row * width + column];
            const uint8_t red = static_cast<uint8_t>(((color >> 11) & 0x1FU) * 255U / 31U);
            const uint8_t green = static_cast<uint8_t>(((color >> 5) & 0x3FU) * 255U / 63U);
            const uint8_t blue = static_cast<uint8_t>((color & 0x1FU) * 255U / 31U);
            const uint8_t luminance = static_cast<uint8_t>(
                (static_cast<uint16_t>(red) * 54U +
                 static_cast<uint16_t>(green) * 183U +
                 static_cast<uint16_t>(blue) * 19U) >> 8U);
            uint8_t threshold = ST7305_MONO_THRESHOLD;
            if (quantize_mode == ST7305QuantizeMode::Bayer4x4) {
                threshold = static_cast<uint8_t>(
                    bayer4x4[((logical_y & 3) << 2) | (logical_x & 3)] * 16U + 8U);
            }

            const uint16_t physical_x = static_cast<uint16_t>(167 - logical_y);
            const uint16_t physical_y = static_cast<uint16_t>(logical_x);
            writePackedPoint(physical_x, physical_y, luminance < threshold);
        }
    }
    markPendingRegion(x, y, width, height);
}

void ST7305_2p9_BW_DisplayDriver::blitMono1(int16_t x, int16_t y, int16_t width,
                                            int16_t height, const uint8_t *pixels,
                                            uint16_t stride_bytes) {
    if (pixels == nullptr || width <= 0 || height <= 0) {
        return;
    }
    st7305_mono1_blit(display_buffer, static_cast<uint16_t>(x), static_cast<uint16_t>(y),
                      static_cast<uint16_t>(width), static_cast<uint16_t>(height), pixels,
                      stride_bytes);
    markPendingRegion(x, y, width, height);
}

void ST7305_2p9_BW_DisplayDriver::setQuantizeMode(ST7305QuantizeMode mode) {
    quantize_mode = mode;
}

ST7305QuantizeMode ST7305_2p9_BW_DisplayDriver::getQuantizeMode() const {
    return quantize_mode;
}

void ST7305_2p9_BW_DisplayDriver::writePoint(uint x, uint y, bool enabled) {
    if(x>=LCD_WIDTH || y>=LCD_HIGH){
        return;
    }
    else{
        // 找到是哪一行的数据
        uint real_x = x/4; // 0->0, 3->0, 4->1, 7->1
        uint real_y = y/2; // 0->0, 1->0, 2->1, 3->1
        uint write_byte_index = real_y*LCD_DATA_WIDTH+real_x;
        uint one_two = (y % 2 == 0)?0:1; // 0 1
        uint line_bit_4 = x % 4; // 0 1 2 3
        uint8_t write_bit = 7-(line_bit_4*2+one_two);

        // Serial.printf("x: %u, y: %u, real_y: %u, real_x: %u, write_byte_index: %u, one_two: %u, line_bit_4: %u, write_bit: %u\n\n", x, y, real_y, real_x, write_byte_index, one_two, line_bit_4, write_bit);

        if (enabled) {
            // 将指定位置的 bit 置为 1
            display_buffer[write_byte_index] |= (1 << write_bit);
        } else {
            // 将指定位置的 bit 置为 0
            display_buffer[write_byte_index] &= ~(1 << write_bit);
        }
    }
}

void ST7305_2p9_BW_DisplayDriver::writePoint(uint x, uint y, uint16_t data) {
    if(x>=LCD_WIDTH || y>=LCD_HIGH){
        return;
    }
    else{
        // 找到是哪一行的数据
        uint real_x = x/4; // 0->0, 3->0, 4->1, 7->1
        uint real_y = y/2; // 0->0, 1->0, 2->1, 3->1
        uint write_byte_index = real_y*LCD_DATA_WIDTH+real_x;
        uint one_two = (y % 2 == 0)?0:1; // 0 1
        uint line_bit_4 = x % 4; // 0 1 2 3
        uint8_t write_bit = 7-(line_bit_4*2+one_two);

        // Serial.printf("x: %u, y: %u, real_y: %u, real_x: %u, write_byte_index: %u, one_two: %u, line_bit_4: %u, write_bit: %u\n\n", x, y, real_y, real_x, write_byte_index, one_two, line_bit_4, write_bit);

        if (data != 0) {
            // 将指定位置的 bit 置为 1
            display_buffer[write_byte_index] |= (1 << write_bit);
        } else {
            // 将指定位置的 bit 置为 0
            display_buffer[write_byte_index] &= ~(1 << write_bit);
        }
    }
}

void ST7305_2p9_BW_DisplayDriver::display() {
    if (pending_region_valid) {
        const int32_t area = static_cast<int32_t>(pending_width) * pending_height;
        const int32_t screen_area = static_cast<int32_t>(384) * 168;
        const bool use_partial = area * 100 < screen_area * 60;
        if (use_partial) {
            displayPartial(pending_x, pending_y, pending_width, pending_height);
        } else {
            address();
            digitalWrite(DC_PIN, HIGH);
            digitalWrite(CS_PIN, LOW);
            transfer_busy = true;
            spiRef.writeBytes(display_buffer, DISPLAY_BUFFER_LENGTH);
            digitalWrite(CS_PIN, HIGH);
            transfer_busy = false;
        }
        pending_region_valid = false;
        return;
    }
    address();
    digitalWrite(DC_PIN, HIGH);
    digitalWrite(CS_PIN, LOW);
    transfer_busy = true;
    spiRef.writeBytes(display_buffer, DISPLAY_BUFFER_LENGTH);
    digitalWrite(CS_PIN, HIGH);
    transfer_busy = false;
}

void ST7305_2p9_BW_DisplayDriver::displayPartial(int16_t x, int16_t y, int16_t width, int16_t height) {
    if (width <= 0 || height <= 0) return;
    const int16_t logical_x0 = max<int16_t>(0, x);
    const int16_t logical_y0 = max<int16_t>(0, y);
    const int16_t logical_x1 = min<int16_t>(384, x + width);
    const int16_t logical_y1 = min<int16_t>(168, y + height);
    if (logical_x0 >= logical_x1 || logical_y0 >= logical_y1) return;

    const uint16_t physical_x0 = static_cast<uint16_t>(167 - (logical_y1 - 1));
    const uint16_t physical_x1 = static_cast<uint16_t>(167 - logical_y0);
    const uint16_t physical_y0 = static_cast<uint16_t>(logical_x0);
    const uint16_t physical_y1 = static_cast<uint16_t>(logical_x1 - 1);
    /* ST7305 column addresses are 12 physical pixels (three packed bytes),
     * while the framebuffer stores four pixels per byte.  Expanding the
     * window to complete 12 pixel groups preserves edge bits because the
     * source is the complete shadow framebuffer. */
    const uint16_t group_x0 = static_cast<uint16_t>(physical_x0 / 12U);
    /* physical_x1 is exclusive.  Convert the last covered pixel, otherwise
     * an edge exactly on a 12-pixel boundary spills into the next ST7305
     * column group (and can wrap past the panel's final column). */
    const uint16_t group_x1 = static_cast<uint16_t>((physical_x1 - 1U) / 12U);
    const uint16_t row_y0 = static_cast<uint16_t>(physical_y0 >> 1);
    const uint16_t row_y1 = static_cast<uint16_t>(physical_y1 >> 1);
    const uint8_t col_start = static_cast<uint8_t>(0x17U + group_x0);
    const uint8_t col_end = static_cast<uint8_t>(0x17U + group_x1);

    Write_Register(0x2A);
    Write_Parameter(col_start);
    Write_Parameter(col_end);
    Write_Register(0x2B);
    Write_Parameter(static_cast<uint8_t>(row_y0));
    Write_Parameter(static_cast<uint8_t>(row_y1));
    Write_Register(0x2C);
    digitalWrite(DC_PIN, HIGH);
    digitalWrite(CS_PIN, LOW);
    transfer_busy = true;
    const uint16_t byte_x0 = static_cast<uint16_t>(group_x0 * 3U);
    const uint16_t bytes_per_row = static_cast<uint16_t>((group_x1 - group_x0 + 1U) * 3U);
    for (uint16_t row = row_y0; row <= row_y1; ++row) {
        spiRef.writeBytes(display_buffer + static_cast<uint32_t>(row) * LCD_DATA_WIDTH + byte_x0,
                          bytes_per_row);
    }
    digitalWrite(CS_PIN, HIGH);
    transfer_busy = false;
}

void ST7305_2p9_BW_DisplayDriver::markPendingRegion(int16_t x, int16_t y,
                                                    int16_t width, int16_t height) {
    if (width <= 0 || height <= 0) return;
    const int16_t x0 = max<int16_t>(0, x);
    const int16_t y0 = max<int16_t>(0, y);
    const int16_t x1 = min<int16_t>(384, static_cast<int16_t>(x + width));
    const int16_t y1 = min<int16_t>(168, static_cast<int16_t>(y + height));
    if (x0 >= x1 || y0 >= y1) return;
    if (!pending_region_valid) {
        pending_x = x0;
        pending_y = y0;
        pending_width = static_cast<int16_t>(x1 - x0);
        pending_height = static_cast<int16_t>(y1 - y0);
        pending_region_valid = true;
        return;
    }
    const int16_t nx0 = min<int16_t>(pending_x, x0);
    const int16_t ny0 = min<int16_t>(pending_y, y0);
    const int16_t nx1 = max<int16_t>(static_cast<int16_t>(pending_x + pending_width), x1);
    const int16_t ny1 = max<int16_t>(static_cast<int16_t>(pending_y + pending_height), y1);
    pending_x = nx0;
    pending_y = ny0;
    pending_width = static_cast<int16_t>(nx1 - nx0);
    pending_height = static_cast<int16_t>(ny1 - ny0);
}

void ST7305_2p9_BW_DisplayDriver::startPartialTransfer(int16_t x, int16_t y,
                                                        int16_t width, int16_t height,
                                                        const uint8_t *data,
                                                        uint16_t stride_bytes) {
    (void)data;
    (void)stride_bytes;
    /* The Arduino fallback owns a complete packed shadow buffer.  Queue the
     * requested region and let display() perform one bounded synchronous
     * transfer.  An IDF DMA implementation can override this hook. */
    markPendingRegion(x, y, width, height);
}

bool ST7305_2p9_BW_DisplayDriver::isTransferBusy() const {
    return transfer_busy;
}

void ST7305_2p9_BW_DisplayDriver::waitTransferComplete() {
    /* Synchronous fallback has no outstanding work. */
    transfer_busy = false;
}

void ST7305_2p9_BW_DisplayDriver::Initial_ST7305() {
    digitalWrite(RES_PIN, HIGH);	
    delay(10);
    digitalWrite(RES_PIN, LOW);
    delay(10);	
    digitalWrite(RES_PIN, HIGH);	
    delay(10);

    // 7305
    Write_Register(0xD6); //NVM Load Control 
    Write_Parameter(0X13); 
    Write_Parameter(0X02);

    Write_Register(0xD1); //Booster Enable 
    Write_Parameter(0X01); 

    // Write_Register(0xC0); //Gate Voltage Setting 
    // Write_Parameter(0X12); //VGH 00:8V  04:10V  08:12V   0E:15V   12:17V
    // Write_Parameter(0X0A); //VGL 00:-5V   04:-7V   0A:-10V

    // // VLC=3.6V (12/-5)(delta Vp=0.6V)		
    // Write_Register(0xC1); //VSHP Setting (4.8V)	
    // Write_Parameter(0X3C); //VSHP1 	
    // Write_Parameter(0X3E); //VSHP2 	
    // Write_Parameter(0X3C); //VSHP3 	
    // Write_Parameter(0X3C); //VSHP4	

    // Write_Register(0xC2); //VSLP Setting (0.98V)	
    // Write_Parameter(0X23); //VSLP1 	
    // Write_Parameter(0X21); //VSLP2 	
    // Write_Parameter(0X23); //VSLP3 	
    // Write_Parameter(0X23); //VSLP4 	

    // Write_Register(0xC4); //VSHN Setting (-3.6V)	
    // Write_Parameter(0X5A); //VSHN1	
    // Write_Parameter(0X5C); //VSHN2 	
    // Write_Parameter(0X5A); //VSHN3 	
    // Write_Parameter(0X5A); //VSHN4 	

    // Write_Register(0xC5); //VSLN Setting (0.22V)	
    // Write_Parameter(0X37); //VSLN1 	
    // Write_Parameter(0X35); //VSLN2 	
    // Write_Parameter(0X37); //VSLN3 	
    // Write_Parameter(0X37); //VSLN4

    // Write_Register(0xD8); //OSC Setting                                                                                                                                                                              
    // Write_Parameter(0XA6); //Enable OSC, HPM Frame Rate Max = 32hZ
    // Write_Parameter(0XE9); 

    // /*-- HPM=32hz ; LPM=> 0x15=8Hz 0x14=4Hz 0x13=2Hz 0x12=1Hz 0x11=0.5Hz 0x10=0.25Hz---*/
    // Write_Register(0xB2); //Frame Rate Control 
    // Write_Parameter(0X12); //HPM=32hz ; LPM=1hz 



    Write_Register(0xC0); //Gate Voltage Setting 
    Write_Parameter(0X12); //VGH 00:8V  04:10V  08:12V   0E:15V   12:17V
    Write_Parameter(0X0a); //VGL 00:-5V   04:-7V   0A:-10V

    // VLC=3.6V (12/-5)(delta Vp=0.6V)		
    Write_Register(0xC1); //VSHP Setting (4.8V)	
    Write_Parameter(115); //VSHP1 	
    Write_Parameter(0X3E); //VSHP2 	
    Write_Parameter(0X3C); //VSHP3 	
    Write_Parameter(0X3C); //VSHP4	

    Write_Register(0xC2); //VSLP Setting (0.98V)	
    Write_Parameter(0); //VSLP1 	
    Write_Parameter(0X21); //VSLP2 	
    Write_Parameter(0X23); //VSLP3 	
    Write_Parameter(0X23); //VSLP4 	

    Write_Register(0xC4); //VSHN Setting (-3.6V)	
    Write_Parameter(50); //VSHN1	
    Write_Parameter(0X5C); //VSHN2 	
    Write_Parameter(0X5A); //VSHN3 	
    Write_Parameter(0X5A); //VSHN4 	

    Write_Register(0xC5); //VSLN Setting (0.22V)	
    Write_Parameter(50); //VSLN1 	
    Write_Parameter(0X35); //VSLN2 	
    Write_Parameter(0X37); //VSLN3 	
    Write_Parameter(0X37); //VSLN4


    Write_Register(0xD8); //OSC Setting                                                                                                                                                                              
    Write_Parameter(0X80); //Enable OSC, HPM Frame Rate Max = 51hZ
    Write_Parameter(0XE9); 

    /*-- HPM=51hz ; LPM=> 0x15=8Hz 0x14=4Hz 0x13=2Hz 0x12=1Hz 0x11=0.5Hz 0x10=0.25Hz---*/
    Write_Register(0xB2); //Frame Rate Control 
    Write_Parameter(0X12); //HPM=51hz ; LPM=1hz 










    Write_Register(0xB3); //Update Period Gate EQ Control in HPM 
    Write_Parameter(0XE5); 
    Write_Parameter(0XF6); 
    Write_Parameter(0X17);
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X71); 

    Write_Register(0xB4); //Update Period Gate EQ Control in LPM 
    Write_Parameter(0X05); //LPM EQ Control 
    Write_Parameter(0X46); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X77); 
    Write_Parameter(0X76); 
    Write_Parameter(0X45); 

    Write_Register(0x62); //Gate Timing Control
    Write_Parameter(0X32);
    Write_Parameter(0X03);
    Write_Parameter(0X1F);

    Write_Register(0xB7); //Source EQ Enable 
    Write_Parameter(0X13); 

    Write_Register(0xB0); //Gate Line Setting 
    Write_Parameter(0X60); //384 line = 96 * 4

    Write_Register(0x11); //Sleep out 
    delay(120); 

    Write_Register(0xC9); //Source Voltage Select  
    Write_Parameter(0X00); //VSHP1; VSLP1 ; VSHN1 ; VSLN1

    Write_Register(0x36); //Memory Data Access Control
    // Write_Parameter(0X00); //Memory Data Access Control: MX=0 ; DO=0 
    Write_Parameter(0X48); //MX=1 ; DO=1 
    // Write_Parameter(0X4c); //MX=1 ; DO=1 GS=1

    Write_Register(0x3A); //Data Format Select 
    Write_Parameter(0X11); //10:4write for 24bit ; 11: 3write for 24bit

    Write_Register(0xB9); //Gamma Mode Setting 
    Write_Parameter(0X20); //20: Mono 00:4GS  

    Write_Register(0xB8); //Panel Setting 
    Write_Parameter(0x29); // Panel Setting: 0x29: 1-Dot inversion, Frame inversion, One Line Interlace

    //WRITE RAM 168*384
    Write_Register(0x2A); //Column Address Setting 
    Write_Parameter(0X17); 
    Write_Parameter(0X24); // 0X24-0X17=14 // 14*12=168

    Write_Register(0x2B); //Row Address Setting 
    Write_Parameter(0X00); 
    Write_Parameter(0XBF); // 192*2=384
    /*
    Write_Register(0x72); //de-stress off 
    Write_Parameter(0X13);
    */
    Write_Register(0x35); //TE
    Write_Parameter(0X00); //

    Write_Register(0xD0); //Auto power dowb OFF
    // Write_Parameter(0X7F); //Auto power dowb OFF
    Write_Parameter(0XFF); //Auto power dowb ON


    // Write_Register(0x39); //LPM:Low Power Mode ON
    Write_Register(0x38); //HPM:high Power Mode ON

    HPM_MODE = true;
    LPM_MODE = false;

    Write_Register(0x29); //DISPLAY ON  
    // Write_Register(0x28); //DISPLAY OFF  

    // Write_Register(0x21); //Display Inversion On 
    Write_Register(0x20); //Display Inversion Off 

    Write_Register(0xBB); // Enable Clear RAM
    Write_Parameter(0x4F); // CLR=0 ; Enable Clear RAM,clear RAM to 0
}

void ST7305_2p9_BW_DisplayDriver::Low_Power_Mode(){
    if(LPM_MODE){
        HPM_MODE = false;
        LPM_MODE = true;
    }
    else{
        HPM_MODE = false;
        LPM_MODE = true;

        // VLC=3.6V (12/-5)(delta Vp=0.6V)		
        Write_Register(0xC1); //VSHP Setting (4.8V)	
        Write_Parameter(115); //VSHP1 	
        Write_Parameter(0X3E); //VSHP2 	
        Write_Parameter(0X3C); //VSHP3 	
        Write_Parameter(0X3C); //VSHP4	

        Write_Register(0xC2); //VSLP Setting (0.98V)	
        Write_Parameter(0); //VSLP1 	
        Write_Parameter(0X21); //VSLP2 	
        Write_Parameter(0X23); //VSLP3 	
        Write_Parameter(0X23); //VSLP4 	

        Write_Register(0xC4); //VSHN Setting (-3.6V)	
        Write_Parameter(50); //VSHN1	
        Write_Parameter(0X5C); //VSHN2 	
        Write_Parameter(0X5A); //VSHN3 	
        Write_Parameter(0X5A); //VSHN4 	

        Write_Register(0xC5); //VSLN Setting (0.22V)	
        Write_Parameter(50); //VSLN1 	
        Write_Parameter(0X35); //VSLN2 	
        Write_Parameter(0X37); //VSLN3 	
        Write_Parameter(0X37); //VSLN4

        Write_Register(0xC9); //Source Voltage Select  
        Write_Parameter(0X00); //VSHP1; VSLP1 ; VSHN1 ; VSLN1

        delay(20);

        Write_Register(0x39); //LPM:Low Power Mode ON
        delay(100);
    }
}

void ST7305_2p9_BW_DisplayDriver::High_Power_Mode(){
    if(HPM_MODE){
        HPM_MODE = true;
        LPM_MODE = false;
    }
    else{
        HPM_MODE = true;
        LPM_MODE = false;

        Write_Register(0x38); //HPM:high Power Mode ON
        delay(300);

        // VLC=3.6V (12/-5)(delta Vp=0.6V)		
        Write_Register(0xC1); //VSHP Setting (4.8V)	
        Write_Parameter(115); //VSHP1 	
        Write_Parameter(0X3E); //VSHP2 	
        Write_Parameter(0X3C); //VSHP3 	
        Write_Parameter(0X3C); //VSHP4	

        Write_Register(0xC2); //VSLP Setting (0.98V)	
        Write_Parameter(0); //VSLP1 	
        Write_Parameter(0X21); //VSLP2 	
        Write_Parameter(0X23); //VSLP3 	
        Write_Parameter(0X23); //VSLP4 	

        Write_Register(0xC4); //VSHN Setting (-3.6V)	
        Write_Parameter(50); //VSHN1	
        Write_Parameter(0X5C); //VSHN2 	
        Write_Parameter(0X5A); //VSHN3 	
        Write_Parameter(0X5A); //VSHN4 	

        Write_Register(0xC5); //VSLN Setting (0.22V)	
        Write_Parameter(50); //VSLN1 	
        Write_Parameter(0X35); //VSLN2 	
        Write_Parameter(0X37); //VSLN3 	
        Write_Parameter(0X37); //VSLN4

        Write_Register(0xC9); //Source Voltage Select  
        Write_Parameter(0X00); //VSHP1; VSLP1 ; VSHN1 ; VSLN1

        delay(20);
    }
}

void ST7305_2p9_BW_DisplayDriver::display_on(bool enabled){
    if(enabled){
        Write_Register(0x29); //DISPLAY ON  
    }else{
        Write_Register(0x28); //DISPLAY OFF  
    }
}

void ST7305_2p9_BW_DisplayDriver::display_sleep(bool enabled){
    if(enabled){
        if(LPM_MODE){
            Write_Register(0x38); //HPM:high Power Mode ON
            delay(300);
        }
        Write_Register(0x10); //sleep ON  
        delay(100);
    }else{
        Write_Register(0x11); //sleep OFF  
        delay(100);
    }
}

void ST7305_2p9_BW_DisplayDriver::display_Inversion(bool enabled){
    if(enabled){
        Write_Register(0x21); //Display Inversion On 
    }else{
        Write_Register(0x20); //Display Inversion Off 
    }
}

void ST7305_2p9_BW_DisplayDriver::address() {
    Write_Register(0x2A);//Column Address Setting S61~S182
    Write_Parameter(0x17);
    Write_Parameter(0x24); // 0X24-0X17=14 // 14*4*3=168

    Write_Register(0x2B);//Row Address Setting G1~G250
    Write_Parameter(0x00);
    Write_Parameter(0xBF); // 192*2=384

    Write_Register(0x2C);   //write image data
}

void ST7305_2p9_BW_DisplayDriver::Write_Register(uint8_t idat) {
    digitalWrite(DC_PIN, LOW);
    digitalWrite(CS_PIN, LOW);
    spiRef.write(idat);
    digitalWrite(CS_PIN, HIGH);
}

void ST7305_2p9_BW_DisplayDriver::Write_Parameter(uint8_t ddat) {
    digitalWrite(DC_PIN, HIGH);
    digitalWrite(CS_PIN, LOW);
    spiRef.write(ddat);
    digitalWrite(CS_PIN, HIGH);
}
