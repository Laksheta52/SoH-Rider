#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <Adafruit_INA219.h>
#include <TinyGPSPlus.h>
#include <HardwareSerial.h>

// ==== WiFi credentials ====
const char* ssid = "Dontsmuggle";
const char* password = "faisal123";
String serverURL = "http://10.210.136.198:5000/data"; // Flask server address

// ==== DHT11 ====
#define DHTPIN 4
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

// ==== MPU6050 ====
Adafruit_MPU6050 mpu;

// ==== INA219 ====
Adafruit_INA219 ina219;
float battery_capacity_Ah = 2.0;
float soc = 100.0;
float soh = 95.0; // State of Health - starts at 95%
unsigned long lastTime = 0;

// ==== GPS ====
TinyGPSPlus gps;
HardwareSerial SerialGPS(1);

// Synthetic GPS data near VIT Chennai
const double fake_lat = 12.9692;
const double fake_lon = 79.1559;
const double fake_alt = 60.0; // meters

// Synthetic power data
const float fake_voltage = 12.6; // Volts
const float fake_current = -2.5; // Amperes (negative = charging)

// SOH degradation simulation
float soh_degradation_rate = 0.001; // 0.001% per cycle

void setup() {
  Serial.begin(115200);

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected! IP: " + WiFi.localIP().toString());

  Wire.begin(21, 22);
  dht.begin();
  mpu.begin();
  ina219.begin();
  SerialGPS.begin(9600, SERIAL_8N1, 16, 17);

  lastTime = millis();
}

void loop() {
  unsigned long now = millis();
  float dt = (now - lastTime) / 1000.0;
  lastTime = now;

  // Read INA219 data
  float measured_current = ina219.getCurrent_mA() / 1000.0;
  float measured_voltage = ina219.getBusVoltage_V();
  
  // Use ternary operators for synthetic fallbacks
  float current_A = (abs(measured_current) > 0.1) ? measured_current : fake_current + random(-50, 51) / 100.0;
  float bus_voltage = (measured_voltage > 5.0) ? measured_voltage : fake_voltage + random(-20, 21) / 100.0;

  // SOC calculation
  float delta_Ah = current_A * (dt / 3600.0);
  soc -= (delta_Ah / battery_capacity_Ah) * 100.0;
  if (soc > 100.0) soc = 100.0;
  if (soc < 0.0) soc = 0.0;

  // SOH simulation - gradually decreases over time
  soh -= soh_degradation_rate;
  if (soh < 70.0) soh = 70.0; // Minimum SOH threshold

  // MPU6050 data
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  // DHT11 data with synthetic fallback
  float ambient_temp = dht.readTemperature();
  ambient_temp = isnan(ambient_temp) ? 28.5 + random(-20, 21) / 10.0 : ambient_temp;

  // GPS data processing
  while (SerialGPS.available()) {
    gps.encode(SerialGPS.read());
  }

  // Use ternary operators for GPS data fallbacks
  double latitude = gps.location.isValid() ? gps.location.lat() : fake_lat + random(-10, 11) / 10000.0;
  double longitude = gps.location.isValid() ? gps.location.lng() : fake_lon + random(-10, 11) / 10000.0;
  double altitude = gps.altitude.isValid() ? gps.altitude.meters() : fake_alt + random(-5, 6);
  double speed = gps.speed.isValid() ? gps.speed.kmph() : random(0, 61); // 0-60 kmph synthetic speed

  // Create JSON payload
  StaticJsonDocument<400> doc;
  doc["soc_percent"] = soc;
  doc["soh_percent"] = soh; // Added SOH
  doc["battery_voltage"] = bus_voltage;
  doc["battery_current"] = current_A;
  doc["battery_temp"] = temp.temperature;
  doc["vehicle_speed"] = speed;
  doc["latitude"] = latitude;
  doc["longitude"] = longitude;
  doc["altitude"] = altitude;
  doc["acceleration_x"] = a.acceleration.x;
  doc["ambient_temp"] = ambient_temp;
  doc["is_charging"] = (current_A < 0);
  doc["data_source"] = gps.location.isValid() ? "real_gps" : "synthetic_gps";

  String jsonData;
  serializeJson(doc, jsonData);

  // Send data to server
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(serverURL);
    http.addHeader("Content-Type", "application/json");
    int httpResponseCode = http.POST(jsonData);
    Serial.print("HTTP Response: ");
    Serial.println(httpResponseCode);
    Serial.println("Data sent: " + jsonData);
    http.end();
  } else {
    Serial.println("WiFi disconnected, attempting to reconnect...");
    WiFi.begin(ssid, password);
  }

  delay(1000);
}