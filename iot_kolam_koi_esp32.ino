//======================================================
// ESP32 MONITORING TDS + ULTRASONIC + MQTT + OLED
// LOGIKA: JAGA JARAK DI SEKITAR 5 CM
// TDS < 300 = KURAS HANYA SAMPAI 5 CM (ANTI MELUBER)
// TDS > 300 = KURAS TOTAL SAMPAI 20 CM
//======================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ================= OLED =================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

#define OLED_SDA 19
#define OLED_SCL 18

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ================= TDS SENSOR =================
#define TDS_PIN 32

// ================= ULTRASONIC =================
#define TRIG_PIN 22
#define ECHO_PIN 23

// ================= OUTPUT =================
#define RELAY1_PIN 26
#define RELAY2_PIN 27
#define LED_PIN    25

// ================= VARIABLE =================
int nilaiADC = 0;

float voltage = 0;
float tdsValue = 0;

long duration = 0;
float jarak = 0;

// STATUS OUTPUT
int statusRelay1 = 0;
int statusRelay2 = 0;
int statusLed = 0;

// ================= STATE MACHINE POMPA =================
enum StatePompa {
  STATE_IDLE,         // Standby di ~5 cm
  STATE_FILLING,      // Isi (R1) nyala sampai 5 cm
  STATE_DRAIN_SURPLUS,// Kuras (R2) kelebihan air hujan sampai 5 cm
  STATE_DRAIN_FULL    // Kuras total (R2) sampai 20 cm (TDS > 300)
};

StatePompa currentState = STATE_IDLE;

// ================= WIFI MQTT =================
const char* ssid = "Rayon Pertanian Aye-Aye O<<";
const char* password = "PM11raperta##";

const char* mqtt_server =
"98b3a9fdb3c547df82e3c3471b381bd8.s1.eu.hivemq.cloud";

const int mqtt_port = 8883;

const char* mqtt_user = "KOLAM_LELE";
const char* mqtt_pass = "KELOMPOK6agrocer";

WiFiClientSecure espClient;
PubSubClient client(espClient);

// ================= TIMER =================
unsigned long lastSend = 0;
const long interval = 1000;

//======================================================
// MQTT CALLBACK
//======================================================
void callback(char* topic, byte* payload, unsigned int length) {

  String message;

  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.print("Topic : ");
  Serial.print(topic);

  Serial.print(" | Message : ");
  Serial.println(message);

  // ================= RELAY 1 =================
  if (String(topic) == "esp32/relay1") {

    if (message == "ON") {

      digitalWrite(RELAY1_PIN, HIGH);
      statusRelay1 = 1;

    } else {

      digitalWrite(RELAY1_PIN, LOW);
      statusRelay1 = 0;
    }
  }

  // ================= RELAY 2 =================
  if (String(topic) == "esp32/relay2") {

    if (message == "ON") {

      digitalWrite(RELAY2_PIN, HIGH);
      statusRelay2 = 1;

    } else {

      digitalWrite(RELAY2_PIN, LOW);
      statusRelay2 = 0;
    }
  }

  // ================= LED =================
  if (String(topic) == "esp32/led") {

    if (message == "ON") {

      digitalWrite(LED_PIN, HIGH);
      statusLed = 1;

    } else {

      digitalWrite(LED_PIN, LOW);
      statusLed = 0;
    }
  }
}

//======================================================
// RECONNECT MQTT
//======================================================
void reconnect() {

  while (!client.connected()) {

    Serial.println("Connecting MQTT...");

    if (client.connect("ESP32Client",
                       mqtt_user,
                       mqtt_pass)) {

      Serial.println("MQTT Connected");

      // SUBSCRIBE TOPIC CONTROL
      client.subscribe("esp32/relay1");
      client.subscribe("esp32/relay2");
      client.subscribe("esp32/led");

    } else {

      Serial.print("Failed MQTT, state=");
      Serial.println(client.state());

      delay(2000);
    }
  }
}

//======================================================
// BACA TDS
//======================================================
void bacaTDS() {

  nilaiADC = analogRead(TDS_PIN);

  voltage = nilaiADC * (3.3 / 4095.0);

  tdsValue =
  (133.42 * voltage * voltage * voltage
  - 255.86 * voltage * voltage
  + 857.39 * voltage) * 0.5;

  Serial.print("TDS : ");
  Serial.print(tdsValue);
  Serial.println(" ppm");
}

//======================================================
// BACA ULTRASONIC
//======================================================
void bacaUltrasonic() {

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  duration = pulseIn(ECHO_PIN, HIGH);

  jarak = duration * 0.034 / 2;

  Serial.print("Jarak : ");
  Serial.print(jarak);

  Serial.println(" cm");
}

//======================================================
// KONTROL POMPA OTOMATIS (STATE MACHINE)
//======================================================
void kontrolOtomatis() {
  
  switch (currentState) {
    
    case STATE_IDLE:
      // Kedua pompa mati
      digitalWrite(RELAY1_PIN, LOW);
      digitalWrite(RELAY2_PIN, LOW);
      statusRelay1 = 0;
      statusRelay2 = 0;
      
      // PRIORITAS 1: TDS TINGGI -> KURAS TOTAL
      if (tdsValue > 300.0) {
        Serial.println("[STATE] IDLE -> DRAIN_FULL (TDS > 300, kuras total)");
        currentState = STATE_DRAIN_FULL;
      }
      // PRIORITAS 2: AIR RENDAH -> ISI
      else if (jarak > 5.0) {
        Serial.println("[STATE] IDLE -> FILLING (Jarak > 5cm, isi air)");
        currentState = STATE_FILLING;
      }
      // PRIORITAS 3: AIR MELUBER (HUJAN) -> KURAS SEDIKIT
      else if (jarak < 5.0) {
        Serial.println("[STATE] IDLE -> DRAIN_SURPLUS (Jarak < 5cm, air meluber)");
        currentState = STATE_DRAIN_SURPLUS;
      }
      // Jika jarak == 5cm: tetap IDLE (aman)
      break;
      
    case STATE_FILLING:
      // Pompa isi nyala, kuras mati (bergantian)
      digitalWrite(RELAY1_PIN, HIGH);
      digitalWrite(RELAY2_PIN, LOW);
      statusRelay1 = 1;
      statusRelay2 = 0;
      
      // Isi terus sampai BENAR-BENAR 5 cm atau kurang
      if (jarak <= 5.0) {
        Serial.println("[STATE] FILLING -> IDLE (Sampai 5cm)");
        currentState = STATE_IDLE;
      }
      break;
      
    case STATE_DRAIN_SURPLUS:
      // Pompa kuras nyala, isi mati (bergantian)
      // Kuras kelebihan air hujan sampai kembali ke 5 cm
      digitalWrite(RELAY1_PIN, LOW);
      digitalWrite(RELAY2_PIN, HIGH);
      statusRelay1 = 0;
      statusRelay2 = 1;
      
      // Kuras sedikit sampai BENAR-BENAR 5 cm atau lebih
      if (jarak >= 5.0) {
        Serial.println("[STATE] DRAIN_SURPLUS -> IDLE (Air normal di 5cm)");
        currentState = STATE_IDLE;
      }
      break;
      
    case STATE_DRAIN_FULL:
      // Pompa kuras nyala, isi mati (bergantian)
      // Kuras total karena TDS tinggi sampai 20 cm
      digitalWrite(RELAY1_PIN, LOW);
      digitalWrite(RELAY2_PIN, HIGH);
      statusRelay1 = 0;
      statusRelay2 = 1;
      
      // Kuras terus sampai BENAR-BENAR 20 cm atau lebih
      if (jarak >= 20.0) {
        Serial.println("[STATE] DRAIN_FULL -> FILLING (Kuras selesai, gantian isi)");
        currentState = STATE_FILLING;
      }
      break;
  }
}

//======================================================
// OLED RAPI
//======================================================
void tampilOLED() {

  display.clearDisplay();

  display.setTextSize(1);
  display.setTextColor(WHITE);

  // ================= TDS =================
  display.setCursor(0, 0);
  display.print("TDS   : ");
  display.print(tdsValue, 0);
  display.print("ppm");

  // ================= JARAK =================
  display.setCursor(0, 10);
  display.print("JARAK : ");
  display.print(jarak, 1);
  display.print("cm");

  // ================= STATE =================
  display.setCursor(0, 20);
  display.print("STATE : ");
  if (currentState == STATE_IDLE) {
    display.print("IDLE");
  } else if (currentState == STATE_FILLING) {
    display.print("ISI AIR");
  } else if (currentState == STATE_DRAIN_SURPLUS) {
    display.print("BUANG LEBIH");
  } else if (currentState == STATE_DRAIN_FULL) {
    display.print("KURAS TOTAL");
  }

  // GARIS PEMBATAS
  display.drawLine(0, 28, 128, 28, WHITE);

  // ================= RELAY 1 =================
  display.setCursor(0, 36);
  display.print("RELAY1 : ");

  if (statusRelay1 == 1) {
    display.print("ON");
  } else {
    display.print("OFF");
  }

  // ================= RELAY 2 =================
  display.setCursor(0, 46);
  display.print("RELAY2 :");

  if (statusRelay2 == 1) {
    display.print("ON");
  } else {
    display.print("OFF");
  }

  // ================= LED =================
  display.setCursor(70, 46);
  display.print("LED : ");

  if (statusLed == 1) {
    display.print("ON");
  } else {
    display.print("OFF");
  }
  
  // ================= TDS WARNING =================
  display.setCursor(0, 56);
  if (tdsValue > 300.0) {
    display.print("! TDS TINGGI");
  } else {
    display.print("TDS NORMAL");
  }

  display.display();
}

//======================================================
// SETUP
//======================================================
void setup() {

  Serial.begin(115200);

  // ================= OLED =================
  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {

    Serial.println("OLED gagal");
    while (1);
  }

  // ================= PINMODE =================
  pinMode(TDS_PIN, INPUT);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);

  // ================= KONDISI AWAL =================
  digitalWrite(RELAY1_PIN, LOW);
  digitalWrite(RELAY2_PIN, LOW);
  digitalWrite(LED_PIN, LOW);

  // ================= WIFI =================
  WiFi.begin(ssid, password);

  Serial.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {

    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.println("WiFi Connected");

  // ================= MQTT =================
  espClient.setInsecure();

  client.setServer(mqtt_server, mqtt_port);

  client.setCallback(callback);

  // ================= OLED CLEAR =================
  display.clearDisplay();
  display.display();
}

//======================================================
// LOOP
//======================================================
void loop() {

  // MQTT CONNECT
  if (!client.connected()) {

    reconnect();
  }

  client.loop();

  unsigned long now = millis();

  // SEND DATA EVERY 1 SECOND
  if (now - lastSend >= interval) {

    lastSend = now;

    // ================= BACA SENSOR =================
    bacaTDS();

    bacaUltrasonic();

    // ================= KONTROL POMPA OTOMATIS =================
    kontrolOtomatis();

    // ================= OLED =================
    tampilOLED();

    // ================= PUBLISH SENSOR =================
    client.publish("esp32/tds",
                   String(tdsValue).c_str());

    client.publish("esp32/jarak",
                   String(jarak).c_str());

    // ================= PUBLISH STATUS =================
    client.publish("esp32/statusRelay1",
                   String(statusRelay1).c_str());

    client.publish("esp32/statusRelay2",
                   String(statusRelay2).c_str());

    client.publish("esp32/statusLed",
                   String(statusLed).c_str());

    // ================= SERIAL =================
    Serial.println("===== DATA MQTT =====");

    Serial.print("TDS : ");
    Serial.println(tdsValue);

    Serial.print("Jarak : ");
    Serial.println(jarak);

    Serial.print("Relay1 : ");
    Serial.println(statusRelay1);

    Serial.print("Relay2 : ");
    Serial.println(statusRelay2);

    Serial.print("LED : ");
    Serial.println(statusLed);

    Serial.print("State : ");
    if (currentState == STATE_IDLE) Serial.println("IDLE");
    else if (currentState == STATE_FILLING) Serial.println("FILLING");
    else if (currentState == STATE_DRAIN_SURPLUS) Serial.println("DRAIN_SURPLUS");
    else if (currentState == STATE_DRAIN_FULL) Serial.println("DRAIN_FULL");

    Serial.println("=====================");
  }
}
