#include <WiFi.h>
#include <SPIFFS.h>
#include "DHT.h"
#include "MQ135.h"
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>

//Sensor Config
#define DHTPIN 4
#define DHTTYPE DHT22
#define MQ135PIN 32  
DHT dht(DHTPIN, DHTTYPE);
MQ135 mq135_sensor(MQ135PIN);

//Wifi
const char* ssid = "Ceced20";
const char* password = "Yroedi75";

AsyncWebServer server(80); //Nge run server web

// Var
unsigned long lastSave = 0;
unsigned long startTime = 0;
float RZERO = 85.89;

//Baca sensor
float readMQ135Avg(int pin, int samples = 20) {
  long total = 0;
  for (int i = 0; i < samples; i++) {
    total += analogRead(pin);
    delay(5);
  }
  return (float)total / samples;
}

// Klasifikasi Status udaranya
String getAirStatus(float ppm) {
  if (ppm < 400) return "Sangat_Bersih";
  else if (ppm < 1000) return "Bersih";
  else if (ppm < 2000) return "Mulai_Tercemar";
  else if (ppm < 5000) return "Tercemar";
  else return "Berbahaya";
}

//Konversi PPM ke CO2
float ppmToPercentCO2(float ppm) {
  return ppm / 10000.0;  // 1% CO₂ = 10,000 ppm
}

//Hapus csv
void recreateCSV() {
  Serial.println(" Membuat ulang file data.csv");
  SPIFFS.remove("/data.csv");  // hapus file lama kalo ada
  File file = SPIFFS.open("/data.csv", FILE_WRITE);
  if (file) {
    file.println("timestamp,temperature_C,humidity_percent,adc_raw,voltage_V,ppm,co2_percent,status");
    file.close();
    Serial.println(" File data.csv baru berhasil dibuat!");
    startTime = millis();
  } else {
    Serial.println(" Gagal membuat file data.csv!");
  }
}

//Reset csv
void resetCSV() {
  Serial.println(" Mengosongkan isi file data.csv dan reset waktu ke 0...");
  recreateCSV();
  Serial.println(" File CSV direset dan waktu dimulai dari 0!\n");
}

//Setup awal dr prog
void setup() {
  Serial.begin(115200);
  dht.begin();
  analogSetPinAttenuation(MQ135PIN, ADC_11db);

  if (!SPIFFS.begin(true)) {
    Serial.println(" Gagal memulai SPIFFS");
    return;
  }

  WiFi.begin(ssid, password);
  Serial.print(" Menghubungkan ke WiFi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nTersambung ke WiFi!");
  Serial.print("Alamat IP: ");
  Serial.println(WiFi.localIP());

  // Cek apakah file ada trs oke tdk 
  if (!SPIFFS.exists("/data.csv")) {
    recreateCSV();
  } else {
    File test = SPIFFS.open("/data.csv", FILE_READ);
    if (!test || test.size() < 30) { // kalau file rusak / kosong
      recreateCSV();
    } else {
      Serial.println("File data.csv ditemukan dan valid.");
      test.close();
      startTime = millis();
    }
  }

//fungsi dari si endpoint buat nge download file
  server.on("/download", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!SPIFFS.exists("/data.csv")) {
      recreateCSV();
      request->send(404, "text/plain", "File hilang, dibuat ulang otomatis!");
      return;
    }
    request->send(SPIFFS, "/data.csv", "text/csv", true);
  });

//endpoint reset csv
  server.on("/reset", HTTP_GET, [](AsyncWebServerRequest *request) {
    resetCSV();
    request->send(200, "text/plain", "File CSV direset dan waktu dimulai dari 0!");
  });

//Endpoint untuk data json buat nanti di tampilakn ke dashboard
  server.on("/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    float h = dht.readHumidity();
    float t = dht.readTemperature();
    float adcAvg = readMQ135Avg(MQ135PIN);
    float voltage = adcAvg * (3.3 / 4095.0);
    float RL = 10.0;
    float Rs = ((3.3 * RL) / voltage) - RL;
    float ratio = Rs / RZERO;
    float ppm = 116.6020682 * pow((Rs / RZERO), -2.769034857);
    float co2Percent = ppmToPercentCO2(ppm);
    String airStatus = getAirStatus(ppm);

    String json = "{";
    json += "\"temperature\":" + String(t, 2) + ",";
    json += "\"humidity\":" + String(h, 2) + ",";
    json += "\"ppm\":" + String(ppm, 2) + ",";
    json += "\"co2\":" + String(co2Percent, 4) + ",";
    json += "\"status\":\"" + airStatus + "\"";
    json += "}";
    request->send(200, "application/json", json);
  });

//Kode dari dashboard web nya
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    String html = R"rawliteral(
      <!DOCTYPE html>
      <html>
      <head>
        <meta charset="UTF-8">
        <title>ESP32 Environmental Dashboard</title>
        <style>
          body { font-family: Arial; text-align: center; background: #f8f9fa; color: #333; }
          h2 { color: #0066cc; }
          .card { background: white; border-radius: 10px; display: inline-block; padding: 20px; margin: 10px; box-shadow: 0 0 10px rgba(0,0,0,0.1); }
          span { font-weight: bold; font-size: 1.2em; color: #0077aa; }
          button { padding: 10px 20px; font-size: 1em; border: none; border-radius: 8px; background: #dc3545; color: white; cursor: pointer; margin-top: 15px; }
          button:hover { background: #c82333; }
        </style>
      </head>
      <body>
        <h2>🌍 ESP32 Environmental Monitor</h2>
        <div class="card">
          <p>Suhu: <span id="temp">--</span> °C</p>
          <p>Kelembapan: <span id="hum">--</span> %</p>
          <p>PPM: <span id="ppm">--</span></p>
          <p>CO₂: <span id="co2">--</span> %</p>
          <p>Status Udara: <span id="status">--</span></p>
          <button onclick="resetCSV()"> Reset Data CSV</button>
        </div>
        <p><a href="/download"> Unduh Data CSV</a></p>
        <p id="msg"></p>

        <script>
          async function updateData() {
            const res = await fetch('/data');
            const d = await res.json();
            document.getElementById('temp').innerText = d.temperature;
            document.getElementById('hum').innerText = d.humidity;
            document.getElementById('ppm').innerText = d.ppm;
            document.getElementById('co2').innerText = d.co2;
            document.getElementById('status').innerText = d.status;
          }

          async function resetCSV() {
            const res = await fetch('/reset');
            const msg = await res.text();
            document.getElementById('msg').innerText = msg;
          }

          setInterval(updateData, 1000);
          updateData();
        </script>
      </body>
      </html>
    )rawliteral";
    request->send(200, "text/html", html);
  });

  server.begin();
  Serial.println(" Server web aktif!");
  startTime = millis();
}

//looping
void loop() {
  unsigned long now = millis();
  if (now - lastSave >= 2000) {
    lastSave = now;

    float h = dht.readHumidity();
    float t = dht.readTemperature();
    if (isnan(h) || isnan(t)) {
      Serial.println(" Gagal membaca DHT22!");
      return;
    }

    float adcAvg = readMQ135Avg(MQ135PIN);
    float voltage = adcAvg * (3.3 / 4095.0);
    float RL = 10.0;
    float Rs = ((3.3 * RL) / voltage) - RL;
    float ratio = Rs / RZERO;
    float ppm = 116.6020682 * pow((Rs / RZERO), -2.769034857);
    float co2Percent = ppmToPercentCO2(ppm);
    String airStatus = getAirStatus(ppm);

    unsigned long waktu = (millis() - startTime) / 1000;

    Serial.printf("T: %.2f°C | RH: %.2f%% | PPM: %.2f | CO₂: %.4f%% | Time: %lus | Status: %s\n",
                  t, h, ppm, co2Percent, waktu, airStatus.c_str());

    File file = SPIFFS.open("/data.csv", FILE_APPEND);
    if (file) {
      file.printf("%lu,%.2f,%.2f,%.0f,%.2f,%.2f,%.4f,%s\n",
                  waktu, t, h, adcAvg, voltage, ppm, co2Percent, airStatus.c_str());
      file.close();
    } else {
      Serial.println("File hilang, membuat ulang...");
      recreateCSV();
    }
  }
}
