#include <PCA9557.h>
#include <lvgl.h>
#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ArduinoJson.h>
// #include "touch.h"

#include "ui.h"

class LGFX : public lgfx::LGFX_Device
{
public:

  lgfx::Bus_RGB     _bus_instance;
  lgfx::Panel_RGB   _panel_instance;

  LGFX(void)
  {


    {
      auto cfg = _bus_instance.config();
      cfg.panel = &_panel_instance;
      
      cfg.pin_d0  = GPIO_NUM_15; // B0
      cfg.pin_d1  = GPIO_NUM_7;  // B1
      cfg.pin_d2  = GPIO_NUM_6;  // B2
      cfg.pin_d3  = GPIO_NUM_5;  // B3
      cfg.pin_d4  = GPIO_NUM_4;  // B4
      
      cfg.pin_d5  = GPIO_NUM_9;  // G0
      cfg.pin_d6  = GPIO_NUM_46; // G1
      cfg.pin_d7  = GPIO_NUM_3;  // G2
      cfg.pin_d8  = GPIO_NUM_8;  // G3
      cfg.pin_d9  = GPIO_NUM_16; // G4
      cfg.pin_d10 = GPIO_NUM_1;  // G5
      
      cfg.pin_d11 = GPIO_NUM_14; // R0
      cfg.pin_d12 = GPIO_NUM_21; // R1
      cfg.pin_d13 = GPIO_NUM_47; // R2
      cfg.pin_d14 = GPIO_NUM_48; // R3
      cfg.pin_d15 = GPIO_NUM_45; // R4

      cfg.pin_henable = GPIO_NUM_41;
      cfg.pin_vsync   = GPIO_NUM_40;
      cfg.pin_hsync   = GPIO_NUM_39;
      cfg.pin_pclk    = GPIO_NUM_0;
      cfg.freq_write  = 15000000;

      cfg.hsync_polarity    = 0;
      cfg.hsync_front_porch = 40;
      cfg.hsync_pulse_width = 48;
      cfg.hsync_back_porch  = 40;
      
      cfg.vsync_polarity    = 0;
      cfg.vsync_front_porch = 1;
      cfg.vsync_pulse_width = 31;
      cfg.vsync_back_porch  = 13;

      cfg.pclk_active_neg   = 1;
      cfg.de_idle_high      = 0;
      cfg.pclk_idle_high    = 0;

      _bus_instance.config(cfg);
    }
            {
      auto cfg = _panel_instance.config();
      cfg.memory_width  = 800;
      cfg.memory_height = 480;
      cfg.panel_width  = 800;
      cfg.panel_height = 480;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      _panel_instance.config(cfg);
    }
    _panel_instance.setBus(&_bus_instance);
    setPanel(&_panel_instance);

  }
};


LGFX lcd;


//UI
#define TFT_BL 2
SPIClass& spi = SPI;
#include "touch.h"

/* Change to your screen resolution */
static uint32_t screenWidth;
static uint32_t screenHeight;
static lv_disp_draw_buf_t draw_buf;
//static lv_color_t *disp_draw_buf;
static lv_color_t disp_draw_buf[800 * 480 / 15];
static lv_disp_drv_t disp_drv;

uint8_t stStatusResponse = 0;
char stStatus[8] = "Offline";
char piStatus[8] = "Offline";

/* Display flushing */
void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p)
{

  uint32_t w = (area->x2 - area->x1 + 1);
  uint32_t h = (area->y2 - area->y1 + 1);
  

  //lcd.fillScreen(TFT_WHITE);
  #if (LV_COLOR_16_SWAP != 0)
    lcd.pushImageDMA(area->x1, area->y1, w, h,(lgfx::rgb565_t*)&color_p->full);
  #else
    lcd.pushImageDMA(area->x1, area->y1, w, h,(lgfx::rgb565_t*)&color_p->full);//
  #endif

  lv_disp_flush_ready(disp);

}

/* Touchpad function */
void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data)
{
  if (touch_has_signal())
  {
    if (touch_touched())
    {
      data->state = LV_INDEV_STATE_PR;

      /*Set the coordinates*/
      data->point.x = touch_last_x;
      data->point.y = touch_last_y;
      // Serial.print("Touch X: ");
      // Serial.print(touch_last_x);
      // Serial.print(", Touch Y: ");
      // Serial.println(touch_last_y);
    }
    else if (touch_released())
    {
      data->state = LV_INDEV_STATE_REL;
    }
  }
  else
  {
    data->state = LV_INDEV_STATE_REL;
  }
  delay(15);
}

/* Status update for "System" lables */
void updateStStatus(char status[8]) {
  if (strcmp(status, stStatus) != 0) {
    strncpy(stStatus, status, sizeof(stStatus) - 1);
    stStatus[sizeof(stStatus) - 1] = '\0';
    lv_label_set_text(ui_Stm32Status, stStatus);
  }
}

void updatePiStatus(char status[8]) {
  if (strcmp(status, piStatus) != 0) {
    strncpy(piStatus, status, sizeof(piStatus) - 1);
    piStatus[sizeof(piStatus) - 1] = '\0';
    lv_label_set_text(ui_OrangePiStatus, piStatus);
  }
}



#define STM32_ADDR 0x32


char humidity[8] = "99";
char temperature[8] = "99";

uint8_t two[2];
uint8_t h, t;


bool stm32_write_cmd(uint8_t reg, const uint8_t* data, size_t n)
{
  Wire.beginTransmission(STM32_ADDR);
  Wire.write(reg);
  for (size_t i=0; i<n; ++i) Wire.write(data[i]);
  uint8_t err = Wire.endTransmission(true);  // STOP
  return (err == 0);
}

// read helper
bool stm32_read_reg(uint8_t reg, uint8_t* buf, size_t n)
{
  Wire.beginTransmission(STM32_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(true) != 0) {
    Serial.println("Error in endTransmission");
    return false;
    
  }  // STOP, then new read
  delay(2);
  size_t got = Wire.requestFrom((int)STM32_ADDR, (int)n);
  if (got != n) return false;
  for (size_t i=0; i<n; ++i) buf[i] = Wire.read();
  return true;
}


bool readSTMStatus() {
  for (uint8_t i=0; i<3; i++) { // Retry 3 times.
    
    if (stm32_read_reg(0x00, &stStatusResponse, 1)) {
      Serial.print("STM32 Status receieved:");
      Serial.println(stStatusResponse);
      return true;
    } 
    delay(10);
  }
  
  Serial.println("Fail reading STM32 status");
  stStatusResponse = 0;
  return false;
  
}

bool readTempHumidFromSTM() {
  // Temp + Humid
  if (stm32_read_reg(0x01, two, 2)) {
    Serial.print("Humidity: ");
    Serial.print(two[0]);
    Serial.print("% Temperature: ");
    Serial.print(two[1]);
    Serial.println("C");
    sprintf(humidity, "%u%%", two[0]);
    sprintf(temperature, "%uC", two[1]);
    return true;
  } else {
    Serial.println("Error reading reg 0x01 from STM32");
    return false;
  }
}
void setup()
{
  
  // WiFi.mode(WIFI_STA);
  // WiFi.begin(ssid, pass);
  // while (WiFi.status() != WL_CONNECTED) { delay(300); Serial.print("."); }
  // Serial.println("\nWiFi OK, IP: " + WiFi.localIP().toString());

  // udp.begin(LISTEN_PORT);

  
  //IO口引脚
  pinMode(38, OUTPUT);
  digitalWrite(38, LOW);
  uint32_t speed = 100000;
  Wire.begin(19, 20, speed);
  Serial.begin(115200);

  
  // Init Display
  lcd.begin();
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextSize(2);
  delay(1000);
  
  lv_init();


  // Init touch device
  touch_init();

  screenWidth = lcd.width();
  screenHeight = lcd.height();

  lv_disp_draw_buf_init(&draw_buf, disp_draw_buf, NULL, screenWidth * screenHeight / 15); //4

  /* Initialize the display */
  lv_disp_drv_init(&disp_drv);
  /* Change the following line to your display resolution */
  disp_drv.hor_res = screenWidth;
  disp_drv.ver_res = screenHeight;
  disp_drv.flush_cb = my_disp_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_t* disp = lv_disp_drv_register(&disp_drv);
  // lv_disp_set_rotation(disp, LV_DISP_ROT_90);


  /* Initialize the (dummy) input device driver */
  static lv_indev_drv_t indev_drv;
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = my_touchpad_read;
  lv_indev_drv_register(&indev_drv);
  #ifdef TFT_BL
 
    //digitalWrite(TFT_BL, HIGH);
    ledcSetup(1, 300, 8);
    ledcAttachPin(TFT_BL, 1);
    ledcWrite(1, 255); /* Screen brightness can be modified by adjusting this parameter. (0-255) */
  #endif
 
  #ifdef TFT_BL
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, LOW); 
  delay(500);
  digitalWrite(TFT_BL, HIGH);
  #endif

  
  ui_init();//开机UI界面
  

  lv_timer_handler();
}




#define LOOP_DELAY 20
#define DHT_POLL_DELAY 2000
uint16_t last_poll = 0;
void loop()
{
  if (last_poll >= DHT_POLL_DELAY) {
    last_poll = 0;


    if (readSTMStatus()) {
      if (stStatusResponse == 1) {
        updateStStatus("Online");
      } else {
        updateStStatus("Offline");
      }
    } else {
      updateStStatus("ERROR");
    }
    delay(20);
    if (readTempHumidFromSTM()) {
      lv_label_set_text(ui_Temperature, temperature);
      lv_label_set_text(ui_Humidity, humidity);
    }

    
  }
  lv_timer_handler();
  delay(LOOP_DELAY);
  last_poll = last_poll + LOOP_DELAY;
}
