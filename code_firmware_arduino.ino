#include <Arduino.h>
#include <avr/wdt.h>

const uint8_t PIN_EXCITE_HUM = 4;
const uint8_t PIN_EXCITE_TMP = 5;
const uint8_t PIN_ADC_HUM    = A0;
const uint8_t PIN_ADC_TMP    = A1;

const unsigned long SAMPLE_INTERVAL_MS = 10000UL; // 10 secondes
const float V_REF = 5.0f;

unsigned long lastSampleMs = 0;
unsigned long seqId = 0;
unsigned long sendOk = 0;
unsigned long sendFail = 0;

float readPassiveVoltage(uint8_t excitePin, uint8_t adcPin) {
  digitalWrite(excitePin, HIGH);
  delay(20); // Temps de stabilisation du capteur passif

  int sum = 0;
  const int samples = 8;
  for (int i = 0; i < samples; i++) {
    sum += analogRead(adcPin);
    delayMicroseconds(500);
  }

  digitalWrite(excitePin, LOW); // Coupe l'excitation après mesure

  float rawAvg = (float)sum / (float)samples;
  return (rawAvg * V_REF) / 1023.0f;
}

float voltageToSoilMoisturePct(float vOut, bool &sensorOk) {
  // Exemple à calibrer à sec et dans l'eau sur la serre de 50 m²
  if (vOut <= 0.05f || vOut >= (V_REF - 0.02f)) {
    sensorOk = false;
    return -1.0f;
  }
  sensorOk = true;
  float pct = ((V_REF - vOut) / V_REF) * 100.0f;
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return pct;
}

float voltageToTempC(float vOut, bool &sensorOk) {
  // Pont diviseur avec R_fixe = 10000 ohms et CTN 10k (B = 3950)
  const float rFixed = 10000.0f;
  const float beta = 3950.0f;
  const float r0 = 10000.0f;
  const float t0 = 298.15f; // 25 °C en Kelvin

  if (vOut <= 0.05f || vOut >= (V_REF - 0.05f)) {
    sensorOk = false;
    return -99.0f;
  }
  sensorOk = true;
  float rNtc = rFixed * (vOut / (V_REF - vOut));
  float invT = (1.0f / t0) + (1.0f / beta) * log(rNtc / r0);
  return (1.0f / invT) - 273.15f;
}

bool sendPayloadToCloud(unsigned long seq, float tempC, float humPct, bool ok) {
  // Remplacer ce bloc par l'envoi AT / HTTP / MQTT vers le point d'ingestion Cloud
  if (!ok) {
    Serial.println(F("[RESEAU] Envoi reporte : mesure capteur invalide"));
    return false;
  }

  // Format JSON prêt pour l'ingestion Cloud
  Serial.print(F("{\"seq\":"));
  Serial.print(seq);
  Serial.print(F(",\"temp_c\":"));
  Serial.print(tempC, 2);
  Serial.print(F(",\"soil_hum_pct\":"));
  Serial.print(humPct, 1);
  Serial.println(F("}"));

  // Format CSV équivalent si nécessaire :
  // seq,temp_c,soil_hum_pct

  return true;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_EXCITE_HUM, OUTPUT);
  pinMode(PIN_EXCITE_TMP, OUTPUT);
  digitalWrite(PIN_EXCITE_HUM, LOW);
  digitalWrite(PIN_EXCITE_TMP, LOW);

  // Active le watchdog matériel (8 secondes)
  wdt_enable(WDTO_8S);
  Serial.println(F("[MICRO] Demarrage noeud IoT Terre Verte Tchad (Watchdog 8s actif)"));
}

void loop() {
  wdt_reset(); // Signale que le microcontrôleur est sain

  unsigned long now = millis();
  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;
    seqId++;

    bool humOk = false;
    bool tempOk = false;

    float vHum = readPassiveVoltage(PIN_EXCITE_HUM, PIN_ADC_HUM);
    float humPct = voltageToSoilMoisturePct(vHum, humOk);

    float vTemp = readPassiveVoltage(PIN_EXCITE_TMP, PIN_ADC_TMP);
    float tempC = voltageToTempC(vTemp, tempOk);

    if (!humOk || !tempOk) {
      Serial.print(F("[CAPTEUR] Alerte mesure seq="));
      Serial.print(seqId);
      Serial.print(F(" humOk="));
      Serial.print(humOk);
      Serial.print(F(" vHum="));
      Serial.print(vHum, 3);
      Serial.print(F(" tempOk="));
      Serial.print(tempOk);
      Serial.print(F(" vTemp="));
      Serial.println(vTemp, 3);
    }

    bool sent = sendPayloadToCloud(seqId, tempC, humPct, humOk && tempOk);
    if (sent) {
      sendOk++;
    } else {
      sendFail++;
    }

    float successRate = (seqId > 0) ? ((float)sendOk * 100.0f / (float)seqId) : 0.0f;
    Serial.print(F("[MICRO] seq="));
    Serial.print(seqId);
    Serial.print(F(" ok="));
    Serial.print(sendOk);
    Serial.print(F(" fail="));
    Serial.print(sendFail);
    Serial.print(F(" taux="));
    Serial.print(successRate, 1);
    Serial.println(F("%"));
  }
}
