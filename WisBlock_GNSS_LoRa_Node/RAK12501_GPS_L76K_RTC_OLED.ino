
#include <Wire.h>
#include <TinyGPSPlus.h>      // http://librarymanager/All#TinyGPSPlus
#include "SSD1306Ascii.h"     // http://librarymanager/All#SSD1306Ascii
#include "SSD1306AsciiWire.h"
#include "Melopero_RV3028.h"  // http://librarymanager/All#Melopero_RV3028

// ---------- Settings ----------
#define LOCAL_UTC_OFFSET -5   // Colombia = UTC-5 (no daylight saving). Old code used +8 (HKT)
#define LOCAL_TZ_LABEL   "COL"
#define REPORT_INTERVAL  10000UL  // ms, same as old code

// ---------- OLED ----------
#define I2C_ADDRESS 0x3C
#define RST_PIN -1
#define OLED_FORMAT &Adafruit128x64
SSD1306AsciiWire oled;

// ---------- GPS / RTC ----------
TinyGPSPlus gps;
Melopero_RV3028 rtc;

bool TimeAdjusted = false;
unsigned long g_lastTime = 0;   // simple local timer

// Print to OLED and Serial
void printBoth(const char *s)
{
  oled.println(s);
  Serial.println(s);
}

// Day of week (0 = Sunday ... 6 = Saturday), Sakamoto's algorithm
uint8_t dayOfWeek(int y, int m, int d)
{
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

// Write the GPS (UTC) date/time into the RTC
void setRtcFromGps()
{
  int y  = gps.date.year();
  int mo = gps.date.month();
  int d  = gps.date.day();
  rtc.setTime(y, mo, dayOfWeek(y, mo, d), d,
              gps.time.hour(), gps.time.minute(), gps.time.second());
}

void setup()
{
  pinMode(WB_IO2, OUTPUT);
  digitalWrite(WB_IO2, 0);
  delay(1000);
  digitalWrite(WB_IO2, 1);
  delay(1000);

  pinMode(LED_GREEN, OUTPUT);
  digitalWrite(LED_GREEN, HIGH);
  pinMode(LED_BLUE, OUTPUT);
  digitalWrite(LED_BLUE, LOW);

  Wire.begin();
  oled.begin(OLED_FORMAT, I2C_ADDRESS);
  oled.setFont(System5x7);
  oled.setScrollMode(SCROLL_MODE_AUTO);
  oled.println("\n\n\nWe're live!");

  // Initialize Serial for debug output
  time_t timeout = millis();
  Serial.begin(115200);
  while (!Serial)
  {
    if ((millis() - timeout) < 5000)
      delay(100);
    else
      break;
  }
  delay(2500);
  Serial.println("GPS L76K Example (UART)");
  oled.println("GPS L76K (UART)");

  // RTC init
  rtc.initI2C();
  rtc.writeToRegister(0x35, 0x00);
  rtc.writeToRegister(0x37, 0xB4); // Direct Switching Mode: switch to VBACKUP when VDD < VBACKUP
  rtc.set24HourMode();
  Serial.println(F("RV3028 initialized."));

  // GPS UART
#if defined(_VARIANT_RAK4630_) || defined(_VARIANT_RAK11200_) || defined(_VARIANT_RAK11300_)
  Serial1.begin(9600);
#else
  Serial1.begin(9600, SERIAL_8N1, RX, TX);
#endif
  while (!Serial1)
    ;
  Serial.println("GPS uart init ok!");
}

void reportData()
{
  char buff[32];

  Serial.println("\nGetting GNSS data...");

  // Nothing received from the module at all -> wiring/power problem
  if (gps.charsProcessed() < 10)
  {
    printBoth("GNSS not detected.");
    printBoth("Check wiring.");
    return;
  }

  bool hasFix = gps.location.isValid();
  digitalWrite(LED_GREEN, hasFix ? LOW : HIGH);
  digitalWrite(LED_BLUE,  hasFix ? HIGH : LOW);

  int siv = gps.satellites.isValid() ? gps.satellites.value() : 0;
  sprintf(buff, "SIV: %d", siv);
  printBoth(buff);

  if (hasFix)
  {
    // TinyGPSPlus returns signed values (negative = S / W)
    sprintf(buff, "Lat: %3.6f", gps.location.lat());
    printBoth(buff);
    sprintf(buff, "Long: %3.6f", gps.location.lng());
    printBoth(buff);
    sprintf(buff, "Alt: %3.1f m", gps.altitude.meters());
    printBoth(buff);
    sprintf(buff, "Speed: %3.2f m/s", gps.speed.mps());
    printBoth(buff);
    sprintf(buff, "Heading: %3.2f", gps.course.deg());
    printBoth(buff);
  }
  else
  {
    printBoth("No location fix");
  }

  // GPS time -> local display + RTC sync
  if (gps.time.isValid() && gps.date.isValid() && gps.date.year() >= 2025 && gps.time.age() < 2000)
  {
    // Warning: this only shifts the hour; the date is not adjusted.
    uint8_t hour = (gps.time.hour() + 24 + LOCAL_UTC_OFFSET) % 24;
    sprintf(buff, "gTime: %02d:%02d:%02d %s", hour, gps.time.minute(), gps.time.second(), LOCAL_TZ_LABEL);
    printBoth(buff);

    if (!TimeAdjusted)
    {
      setRtcFromGps();
      TimeAdjusted = true;
    }
    else
    {
      // Re-sync if GPS and RTC differ
      if (gps.date.year()   != rtc.getYear()   || gps.date.month()  != rtc.getMonth()  ||
          gps.date.day()    != rtc.getDate()   || gps.time.hour()   != rtc.getHour()   ||
          gps.time.minute() != rtc.getMinute())
      {
        Serial.println("Readjusting the RTC");
        setRtcFromGps();
      }
    }
  }

  char output_buffer[48];
  sprintf(output_buffer, "RTC DateTime: %04d-%02d-%02d %02d:%02d:%02d",
          rtc.getYear(), rtc.getMonth(), rtc.getDate(),
          rtc.getHour(), rtc.getMinute(), rtc.getSecond());
  Serial.println(output_buffer);

  // OLED is only ~21 characters wide
  sprintf(buff, "RTC: %04d-%02d-%02d", rtc.getYear(), rtc.getMonth(), rtc.getDate());
  oled.println(buff);
  sprintf(buff, "RTC: %02d:%02d:%02d UTC", rtc.getHour(), rtc.getMinute(), rtc.getSecond());
  oled.println(buff);
}

void loop()
{
  
  while (Serial1.available())
  {
    gps.encode(Serial1.read());
  }

  if (millis() - g_lastTime > REPORT_INTERVAL)
  {
    g_lastTime = millis();
    reportData();
  }
}