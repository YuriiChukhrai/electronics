#include "HomeSpan.h"
#include "DHT.h"
#include <Adafruit_SGP40.h>
#include <Adafruit_BMP085.h>

// 1. CUSTOM MACROS (Must be at the very top, outside any functions)
// These create Service::Barometer and Characteristic::AtmosphericPressure
CUSTOM_CHAR(AtmosphericPressure, E863F10F-079E-48FF-8F27-9C2605A29F52, PR+EV, FLOAT, 1013.25, 700, 1200, false);
CUSTOM_SERV(Barometer, E863F00A-079E-48FF-8F27-9C2605A29F52);

// Pin and Sensor Definitions
#define DHTPIN 1       
#define SDA_PIN 0      
#define SCL_PIN 2      
#define ORANGE_LED 15     
#define DHTTYPE DHT22

DHT dht(DHTPIN, DHTTYPE);
Adafruit_SGP40 sgp;
Adafruit_BMP085 bmp;

bool sgpFound = false;
bool bmpFound = false;

// 2. HOMESPAN DEVICE STRUCTURES
struct DEV_Sensors : Service::TemperatureSensor {
  SpanCharacteristic *temp;
  SpanCharacteristic *hum;
  SpanCharacteristic *voc;
  SpanCharacteristic *vocIdx;
  SpanCharacteristic *pres;
  SpanCharacteristic *hic;

  DEV_Sensors() : Service::TemperatureSensor() {
    
    // -- Temperature --
    new Characteristic::Name("Temperature sensor");
    temp = new Characteristic::CurrentTemperature(20);
    temp->setRange(-40, 80);

    // -- Humidity --
    new Service::HumiditySensor();
    hum = new Characteristic::CurrentRelativeHumidity(50);

    // -- Air Quality (SGP40) --
    new Service::AirQualitySensor();
    voc = new Characteristic::AirQuality(1);         // 1-5 scale for Home App
    vocIdx = new Characteristic::VOCDensity(100);    // Raw VOC Index
    vocIdx->setRange(0, 500);

    // -- Barometer (Eve App Support) --
    new Service::Barometer(); 
    new Characteristic::Name("Barometer");
    pres = new Characteristic::AtmosphericPressure();
    pres->setUnit("mbar"); // Eve prefers mbar/hPa

    // -- Heat Index (Treated as a second Temp sensor) --
    new Service::TemperatureSensor();
    new Characteristic::Name("Heat Index");
    new Characteristic::ConfiguredName("Heat Index");
    hic = new Characteristic::CurrentTemperature(20);
    hic->setRange(-50, 100);

    Serial.println("All HomeKit Services Initialized");
  }

  void loop() override {
    // Update every 5 seconds
    if (temp->timeVal() > 5000) {
      digitalWrite(ORANGE_LED, LOW); // LED ON

      float t = dht.readTemperature();
      float h = dht.readHumidity();
      
      if (!isnan(t) && !isnan(h)) {
        temp->setVal(t);
        hum->setVal(h);
        hic->setVal(dht.computeHeatIndex(t, h, false));

        if (bmpFound) {
          float p_hPa = bmp.readPressure() / 100.0F; // BMP180 returns Pascals
          pres->setVal(p_hPa);
        }

        if (sgpFound) {
          int32_t vocIndex = sgp.measureVocIndex(t, h);
          vocIdx->setVal(vocIndex);

          // Map VOC Index to 1-5 AirQuality
          int aqLevel = 1;
          if(vocIndex > 350) aqLevel = 5;
          else if(vocIndex > 250) aqLevel = 4;
          else if(vocIndex > 150) aqLevel = 3;
          else if(vocIndex > 50) aqLevel = 2;
          voc->setVal(aqLevel);
          Serial.printf("T: %.1fC, H: %.1f%%, P: %.1f hPa, HIC: %.1fC, VOC: %d\n", t, h, pres->getVal<float>(), hic->getVal<float>(), vocIndex);
        }
      }
      digitalWrite(ORANGE_LED, HIGH); // LED OFF
    }
  }
};

// 3. SETUP & MAIN LOOP
void setup() {
  Serial.begin(115200);
  delay(2000);
  
  pinMode(ORANGE_LED, OUTPUT);
  digitalWrite(ORANGE_LED, LOW); 

  Wire.begin(SDA_PIN, SCL_PIN);
  dht.begin();
  bmpFound = bmp.begin();
  sgpFound = sgp.begin();

  homeSpan.setPairingCode("{pair code here}");
  homeSpan.setWifiCredentials("{name of your 2.4G WiFi}", "{password}");
  homeSpan.begin(Category::Sensors, "IoT#1 Monitor");

  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Name("XIAO Air Station#1");
      new Characteristic::Manufacturer("YC");
      new Characteristic::Model("XIAO-ESP32C6");
    
    // Instantiate our unified sensor class
    new DEV_Sensors();

  digitalWrite(ORANGE_LED, HIGH); 
  Serial.println("System Ready.");
}

void loop() {
  homeSpan.poll();
  
  // Blink if sensors are disconnected
  if (!sgpFound || !bmpFound) {
    if (millis() % 1000 < 200) digitalWrite(ORANGE_LED, LOW);
    else digitalWrite(ORANGE_LED, HIGH);
  }
}