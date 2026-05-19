#include <WiFi.h>
#include <PubSubClient.h>

// ===================== AĞ ve MQTT AYARLARI =====================

// Wi-Fi ağ adı tanımlanır. Wokwi simülatöründe hazır olarak "Wokwi-GUEST" ağı bulunur.
const char* ssid = "Wokwi-GUEST";

// Wi-Fi şifresi Wokwi-GUEST ağı için boş bırakılır.
const char* password = "";

// MQTT broker adresi tanımlanır.
const char* mqttServer = "broker.hivemq.com";

// MQTT broker port numarası tanımlanır (varsayılan TCP portu 1883).
const int mqttPort = 1883;

// Öğrenci numarası tanımlanır. Topic isimleri bu numara ile başlar.
const char* studentNo = "23100011002";

// Mesafe bilgisinin yayınlanacağı (publish) MQTT topic'i tanımlanır.
String distanceTopic = String(studentNo) + "/mesafe";

// LED açma/kapama komutlarının alınacağı (subscribe) MQTT topic'i tanımlanır.
String ledControlTopic = String(studentNo) + "/led";

// YENİ: Manuel renk seçim komutlarının alınacağı MQTT topic'i tanımlanır.
// Dashboard'dan "RED", "GREEN", "BLUE", "YELLOW", "CYAN", "MAGENTA", "WHITE", "AUTO" mesajları gönderilebilir.
String colorControlTopic = String(studentNo) + "/renk";

// YENİ: Durum bilgisinin JSON olarak yayınlanacağı topic. Dashboard'da renkli gauge için kullanılır.
String statusTopic = String(studentNo) + "/durum";

// ===================== PİN TANIMLAMALARI =====================

// HC-SR04 ultrasonik mesafe sensörünün TRIG (tetikleme) pini.
const int trigPin = 5;

// HC-SR04 ultrasonik mesafe sensörünün ECHO (yankı) pini.
const int echoPin = 18;

// PIR hareket sensörünün OUT (çıkış) pini.
const int pirPin = 19;

// RGB LED kırmızı kanal pini.
const int redPin = 25;

// RGB LED yeşil kanal pini.
const int greenPin = 26;

// RGB LED mavi kanal pini.
const int bluePin = 27;

// ===================== PWM KANALLARI =====================
// RGB LED'in renk yoğunluğunu (parlaklığını) ayarlayabilmek için PWM kanalları kullanılır.
// Her renk kanalı için ayrı bir PWM kanalı tanımlanır.

const int redChannel = 0;     // Kırmızı için PWM kanalı 0
const int greenChannel = 1;   // Yeşil için PWM kanalı 1
const int blueChannel = 2;    // Mavi için PWM kanalı 2
const int pwmFreq = 5000;     // PWM frekansı 5 kHz olarak ayarlanır.
const int pwmResolution = 8;  // PWM çözünürlüğü 8 bit, yani 0-255 arası değer alınabilir.

// ===================== GLOBAL DEĞİŞKENLER =====================

// Wi-Fi istemcisi nesnesi.
WiFiClient espClient;

// MQTT istemcisi nesnesi.
PubSubClient client(espClient);

// Son hareket algılanma zamanı (millis cinsinden).
unsigned long lastMotionTime = 0;

// LED'in yanıp sönmesine izin verilip verilmediğini tutar. Dashboard ON/OFF butonu bu değişkeni değiştirir.
volatile bool ledEnabled = true;

// LED'in anlık AÇIK/KAPALI durumu (Timer ISR tarafından kullanılır).
volatile bool ledState = false;

// Alarm durumu aktif mi? (hareket + 0-200 cm aralığında nesne varsa aktif olur).
volatile bool alarmActive = false;

// Renk modu: true ise AUTO (mesafeye göre otomatik), false ise manuel renk seçimi aktif.
volatile bool autoColorMode = true;

// Manuel modda kullanılacak RGB değerleri (0-255). Başlangıçta beyaz.
volatile int manualR = 255;
volatile int manualG = 255;
volatile int manualB = 255;

// Mesafeye göre otomatik seçilmiş RGB değerleri (auto modda kullanılır).
volatile int autoR = 0;
volatile int autoG = 0;
volatile int autoB = 0;

// Timer (donanımsal zamanlayıcı) nesnesi.
hw_timer_t* timer = NULL;

// ===================== TIMER INTERRUPT (ISR) =====================
// Bu fonksiyon her 500 ms'de bir donanımsal timer tarafından otomatik çağrılır.
// LED'in 500 ms aralıklarla yanıp sönmesi bu ISR ile sağlanır (ödev şartı).

void IRAM_ATTR onTimer() {
  // Alarm aktif ve LED kontrolü açıksa LED durumu tersine çevrilir (toggle).
  if (alarmActive && ledEnabled) {
    // LED durumu tersine çevrilir (AÇIK ↔ KAPALI).
    ledState = !ledState;

    // LED açık durumda ise istenen renkte yakılır.
    if (ledState) {
      // AUTO modda mesafeye göre belirlenen renk, manuel modda kullanıcının seçtiği renk uygulanır.
      if (autoColorMode) {
        ledcWrite(redPin,   autoR);
        ledcWrite(greenPin, autoG);
        ledcWrite(bluePin,  autoB);
      } else {
        ledcWrite(redPin,   manualR);
        ledcWrite(greenPin, manualG);
        ledcWrite(bluePin,  manualB);
      }
    } else {
      // LED kapalı durumda ise tüm kanallar sıfırlanır (LED söner).
      ledcWrite(redPin,   0);
      ledcWrite(greenPin, 0);
      ledcWrite(bluePin,  0);
    }
  } else {
    // Alarm yoksa veya LED kontrolü kapalıysa tüm kanallar kapatılır.
    ledcWrite(redPin,   0);
    ledcWrite(greenPin, 0);
    ledcWrite(bluePin,  0);
    ledState = false;
  }
}

// ===================== WI-FI BAĞLANTISI =====================

void connectWiFi() {
  Serial.print("Wi-Fi baglaniliyor");
  // ESP32 belirtilen Wi-Fi ağına bağlanmaya başlar.
  WiFi.begin(ssid, password);

  // Bağlantı sağlanana kadar 500 ms aralıklarla durum kontrol edilir.
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.println("Wi-Fi baglandi.");
  Serial.print("IP adresi: ");
  Serial.println(WiFi.localIP());
}

// ===================== HC-SR04 MESAFE OKUMA =====================

float readDistanceCM() {
  // TRIG pini önce LOW yapılarak temiz bir başlangıç sağlanır.
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);

  // 10 mikrosaniyelik HIGH sinyali ile sensör tetiklenir (ultrasonik dalga gönderilir).
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // ECHO pininden gelen yankı sinyalinin süresi mikrosaniye cinsinden ölçülür.
  // 30000 µs timeout ile yaklaşık 5 m üzeri ölçümler için bekleme kesilir.
  long duration = pulseIn(echoPin, HIGH, 30000);

  // Sesin havadaki hızı (~340 m/s = 0.034 cm/µs). Gidiş-dönüş olduğu için ikiye bölünür.
  float distance = duration * 0.034 / 2;
  return distance;
}

// ===================== MESAFEYE GÖRE RENK BELİRLEME =====================
// 0-50 cm     → KIRMIZI (kritik yakınlık)
// 50-120 cm   → SARI   (orta seviye uyarı)
// 120-200 cm  → YEŞİL  (uzak ama algılama bölgesinde)
// >200 cm     → LED kapalı (zaten alarmActive false olur)

void updateAutoColor(float distance) {
  if (distance > 0 && distance <= 50) {
    // Kırmızı: R=255, G=0, B=0
    autoR = 255;
    autoG = 0;
    autoB = 0;
  } else if (distance > 50 && distance <= 120) {
    // Sarı: R=255, G=180, B=0 (kırmızı + yeşil karışımı)
    autoR = 255;
    autoG = 180;
    autoB = 0;
  } else if (distance > 120 && distance <= 200) {
    // Yeşil: R=0, G=255, B=0
    autoR = 0;
    autoG = 255;
    autoB = 0;
  } else {
    // Aralık dışında ise LED tamamen kapalı.
    autoR = 0;
    autoG = 0;
    autoB = 0;
  }
}

// ===================== MQTT CALLBACK =====================
// Broker'dan abone olunan topic'lere mesaj geldiğinde bu fonksiyon otomatik çalışır.

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  // Payload byte dizisinden String'e dönüştürülür.
  String message = "";
  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  // Gelen mesaj seri monitöre yazdırılır.
  Serial.print("MQTT [");
  Serial.print(topic);
  Serial.print("] -> ");
  Serial.println(message);

  String topicStr = String(topic);

  // === LED ON/OFF KONTROLÜ ===
  if (topicStr == ledControlTopic) {
    if (message == "ON")  ledEnabled = true;
    if (message == "OFF") ledEnabled = false;
  }

  // === RENK KONTROLÜ ===
  // Dashboard'dan gelen renk komutu işlenir. "AUTO" mesajı otomatik moda geri döndürür.
  else if (topicStr == colorControlTopic) {
    if (message == "AUTO") {
      autoColorMode = true;
    } else if (message == "RED") {
      autoColorMode = false;
      manualR = 255; manualG = 0;   manualB = 0;
    } else if (message == "GREEN") {
      autoColorMode = false;
      manualR = 0;   manualG = 255; manualB = 0;
    } else if (message == "BLUE") {
      autoColorMode = false;
      manualR = 0;   manualG = 0;   manualB = 255;
    } else if (message == "YELLOW") {
      autoColorMode = false;
      manualR = 255; manualG = 200; manualB = 0;
    } else if (message == "CYAN") {
      autoColorMode = false;
      manualR = 0;   manualG = 255; manualB = 255;
    } else if (message == "MAGENTA") {
      autoColorMode = false;
      manualR = 255; manualG = 0;   manualB = 255;
    } else if (message == "WHITE") {
      autoColorMode = false;
      manualR = 255; manualG = 255; manualB = 255;
    }
  }
}

// ===================== MQTT YENİDEN BAĞLANTI =====================

void reconnectMQTT() {
  while (!client.connected()) {
    Serial.print("MQTT baglaniliyor...");
    String clientId = "ESP32Client-" + String(random(0xffff), HEX);
    client.setKeepAlive(60);

    if (client.connect(clientId.c_str())) {
      Serial.println("baglandi.");
      // İki kontrol topic'ine de abone olunur.
      client.subscribe(ledControlTopic.c_str());
      client.subscribe(colorControlTopic.c_str());
      Serial.print("Abone: "); Serial.println(ledControlTopic);
      Serial.print("Abone: "); Serial.println(colorControlTopic);
    } else {
      Serial.print("hata, rc=");
      Serial.print(client.state());
      Serial.println(" 2 sn sonra tekrar denenecek.");
      delay(2000);
    }
  }
}

// ===================== SETUP =====================

void setup() {
  // Seri port 115200 baud hızında başlatılır.
  Serial.begin(115200);

  // Sensör pinleri yönlendirilir.
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(pirPin, INPUT);

  // RGB LED için PWM yapılandırılır (Arduino-ESP32 v3.x API'si).
  // ledcAttach: pin, frekans, çözünürlük (bit). Kanal otomatik atanır.
  ledcAttach(redPin,   pwmFreq, pwmResolution);
  ledcAttach(greenPin, pwmFreq, pwmResolution);
  ledcAttach(bluePin,  pwmFreq, pwmResolution);

  // Başlangıçta LED tamamen kapalı (v3'te ledcWrite artık pin numarası alır).
  ledcWrite(redPin,   0);
  ledcWrite(greenPin, 0);
  ledcWrite(bluePin,  0);

  // Wi-Fi bağlantısı kurulur.
  connectWiFi();

  // MQTT broker ve callback ayarlanır.
  client.setServer(mqttServer, mqttPort);
  client.setCallback(mqttCallback);

  // Donanımsal timer 1 MHz frekansta başlatılır (1 tick = 1 µs).
  timer = timerBegin(1000000);

  // Timer'a ISR fonksiyonu bağlanır.
  timerAttachInterrupt(timer, &onTimer);

  // 500.000 µs = 500 ms aralıklarla ISR tetiklenir (otomatik yeniden başlar).
  timerAlarm(timer, 500000, true, 0);
}

// ===================== LOOP =====================

void loop() {
  // MQTT bağlantısı koparsa yeniden bağlanılır.
  if (!client.connected()) {
    reconnectMQTT();
  }
  // MQTT işlemleri arka planda devam eder.
  client.loop();

  // PIR sensöründen hareket okunur (HIGH = hareket var).
  int motionDetected = digitalRead(pirPin);

  // HC-SR04'ten mesafe okunur.
  float distance = readDistanceCM();

  // Seri monitöre debug bilgisi yazılır.
  Serial.print("Hareket: ");
  Serial.print(motionDetected);
  Serial.print(" | Mesafe: ");
  Serial.print(distance);
  Serial.println(" cm");

  // Hareket varsa son hareket zamanı güncellenir.
  if (motionDetected == HIGH) {
    lastMotionTime = millis();
  }

  // Mesafe değeri broker'a yayınlanır (Node-RED gauge için).
  String distanceMessage = String(distance, 1);
  client.publish(distanceTopic.c_str(), distanceMessage.c_str());

  // Son 5 sn içinde hareket olmuş VE mesafe 0-200 cm aralığında ise alarm aktif olur.
  if ((millis() - lastMotionTime < 5000) && distance > 0 && distance <= 200) {
    alarmActive = true;
  } else {
    alarmActive = false;
  }

  // AUTO modda mesafeye göre LED rengini güncelle.
  if (autoColorMode) {
    updateAutoColor(distance);
  }

  // Durum bilgisi JSON formatında yayınlanır. Dashboard'da kullanışlı olur.
  // Örnek: {"mesafe":42.5,"alarm":1,"led":1,"mod":"AUTO","r":255,"g":0,"b":0}
  String statusJson = "{";
  statusJson += "\"mesafe\":" + String(distance, 1) + ",";
  statusJson += "\"alarm\":"  + String(alarmActive ? 1 : 0) + ",";
  statusJson += "\"led\":"    + String(ledEnabled ? 1 : 0) + ",";
  statusJson += "\"mod\":\""  + String(autoColorMode ? "AUTO" : "MANUAL") + "\",";
  if (autoColorMode) {
    statusJson += "\"r\":" + String(autoR) + ",";
    statusJson += "\"g\":" + String(autoG) + ",";
    statusJson += "\"b\":" + String(autoB);
  } else {
    statusJson += "\"r\":" + String(manualR) + ",";
    statusJson += "\"g\":" + String(manualG) + ",";
    statusJson += "\"b\":" + String(manualB);
  }
  statusJson += "}";
  client.publish(statusTopic.c_str(), statusJson.c_str());

  // Döngünün çok hızlı çalışmaması için 500 ms beklenir.
  delay(500);
}
