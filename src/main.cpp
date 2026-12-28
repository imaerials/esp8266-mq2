// Detector de gas con ESP8266 (LoLin NodeMCU V3) + modulo MQ-2.
// Proyecto casero: NO reemplaza a un detector de gas certificado.
//
// Conexion:
//   MQ-2 VCC -> VU (5V)
//   MQ-2 GND -> G
//   MQ-2 AO  -> A0 a traves de una resistencia o divisor (ver FACTOR_DIVISOR)
#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <WiFiManager.h>
#include "pagina.h"

// Cuanto mayor es el voltaje en AO que en A0. Al cambiarlo hay que recalibrar.
//   1.0    = AO directo a A0 (no recomendado)
//   1.5625 = una resistencia de 180k en serie
//   2.0    = dos resistencias de 10k
const float FACTOR_DIVISOR = 1.0;

char redConfig[16];  // gas-sensor-XXXX, con los ultimos 4 digitos de la MAC
const char CLAVE_CONFIG[] = "detectorgas";

const uint32_t PRECALENTAMIENTO_MIN_MS = 5 * 60000UL;
const uint32_t PRECALENTAMIENTO_MAX_MS = 15 * 60000UL;
const float VARIACION_ESTABLE = 0.03;  // entre un minuto y el siguiente
const uint32_t CALIBRACION_MS = 30000;
const float VARIACION_CALIBRACION = 0.10;

const int LECTURA_MINIMA = 25;    // por debajo: sin sensor (A0 al aire lee ~18)
const int LECTURAS_SEGUIDAS = 3;  // para confirmar alarma o falta de sensor
const float RELACION_ALARMA = 0.50;  // resistencia respecto del aire limpio
const float RELACION_NORMAL = 0.65;  // la alarma se apaga recien por encima

const uint32_t PORTAL_S = 180;
const uint32_t REINTENTO_WIFI_MS = 120000;

enum class Estado { SIN_SENSOR, PRECALENTANDO, SIN_CALIBRAR, CALIBRANDO, NORMAL, ALARMA };
const char* const NOMBRES[] = {"SIN_SENSOR", "PRECALENTANDO", "SIN_CALIBRAR",
                               "CALIBRANDO", "NORMAL", "ALARMA"};

struct Calibracion {
  uint32_t marca;
  float factor;
  float rsAire;
  uint32_t control;
};
const uint32_t MARCA = 0x4D513201;

Estado estado = Estado::PRECALENTANDO;
uint32_t inicioEstado = 0;
uint32_t ultimaLectura = 0;
int lectura = 0;
int maximo = 0;
float rsAire = 0;  // 0 = sin calibrar
int bajasSeguidas = 0;
int gasSeguidas = 0;
const char* aviso = "";

uint32_t sumaMinuto = 0;
int muestrasMinuto = 0;
float promedioPrevio = 0;
bool estable = false;

float sumaRs = 0;
int muestrasCal = 0;
int minCal = 0;
int maxCal = 0;

WiFiManager wm;
ESP8266WebServer server(80);
bool servidorActivo = false;
bool abrirPortal = false;
uint32_t sinWifiDesde = 0;

// Resistencia del sensor en multiplos de la de carga (RL se cancela al comparar).
float calcularRs(int cruda) {
  const float v = constrain(cruda * 3.3f / 1023.0f * FACTOR_DIVISOR, 0.01f, 4.95f);
  return 5.0f / v - 1.0f;
}

uint32_t calcularControl(const Calibracion& c) {
  uint32_t f, r;
  memcpy(&f, &c.factor, 4);
  memcpy(&r, &c.rsAire, 4);
  return c.marca ^ f ^ (r * 31) ^ 0xA5A5A5A5;
}

void cargarCalibracion() {
  Calibracion c;
  EEPROM.get(0, c);
  if (c.marca == MARCA && c.control == calcularControl(c) &&
      c.factor == FACTOR_DIVISOR && c.rsAire > 0)
    rsAire = c.rsAire;
}

bool guardarCalibracion(float rs) {
  Calibracion c{MARCA, FACTOR_DIVISOR, rs, 0};
  c.control = calcularControl(c);
  EEPROM.put(0, c);
  return EEPROM.commit();
}

int leerSensor() {
  uint32_t total = 0;
  for (int i = 0; i < 16; i++) {
    total += analogRead(A0);
    delay(2);
  }
  return total / 16;
}

void cambiarEstado(Estado nuevo) {
  estado = nuevo;
  inicioEstado = millis();
  gasSeguidas = 0;
  if (nuevo == Estado::PRECALENTANDO) {
    sumaMinuto = 0;
    muestrasMinuto = 0;
    promedioPrevio = 0;
    estable = false;
  }
}

Estado estadoDeReposo() {
  return rsAire > 0 ? Estado::NORMAL : Estado::SIN_CALIBRAR;
}

void medirEstabilidad() {
  sumaMinuto += lectura;
  if (++muestrasMinuto < 60) return;
  const float promedio = sumaMinuto / 60.0f;
  estable = promedioPrevio > 0 &&
            fabsf(promedio - promedioPrevio) < promedioPrevio * VARIACION_ESTABLE;
  promedioPrevio = promedio;
  sumaMinuto = 0;
  muestrasMinuto = 0;
}

void iniciarCalibracion() {
  sumaRs = 0;
  muestrasCal = 0;
  minCal = 1023;
  maxCal = 0;
  aviso = "";
  cambiarEstado(Estado::CALIBRANDO);
}

void terminarCalibracion() {
  const float promedio = sumaRs / muestrasCal;
  if (maxCal - minCal > minCal * VARIACION_CALIBRACION) {
    aviso = "Calibracion cancelada: la lectura no estaba estable.";
  } else if (!guardarCalibracion(promedio)) {
    aviso = "No se pudo guardar la calibracion.";
  } else {
    rsAire = promedio;
    maximo = lectura;
    aviso = "Calibracion guardada.";
  }
  cambiarEstado(estadoDeReposo());
}

void actualizar() {
  bajasSeguidas = lectura < LECTURA_MINIMA ? bajasSeguidas + 1 : 0;
  if (bajasSeguidas >= LECTURAS_SEGUIDAS) {
    if (estado != Estado::SIN_SENSOR) cambiarEstado(Estado::SIN_SENSOR);
    return;
  }

  const uint32_t transcurrido = millis() - inicioEstado;
  const float rs = calcularRs(lectura);
  if (estado != Estado::PRECALENTANDO && estado != Estado::SIN_SENSOR)
    maximo = max(maximo, lectura);

  switch (estado) {
    case Estado::SIN_SENSOR:
      if (bajasSeguidas == 0) cambiarEstado(Estado::PRECALENTANDO);
      break;

    case Estado::PRECALENTANDO:
      medirEstabilidad();
      if ((transcurrido >= PRECALENTAMIENTO_MIN_MS && estable) ||
          transcurrido >= PRECALENTAMIENTO_MAX_MS)
        cambiarEstado(estadoDeReposo());
      break;

    case Estado::SIN_CALIBRAR:
      break;

    case Estado::CALIBRANDO:
      sumaRs += rs;
      muestrasCal++;
      minCal = min(minCal, lectura);
      maxCal = max(maxCal, lectura);
      if (transcurrido >= CALIBRACION_MS) terminarCalibracion();
      break;

    case Estado::NORMAL:
      gasSeguidas = rs <= rsAire * RELACION_ALARMA ? gasSeguidas + 1 : 0;
      if (gasSeguidas >= LECTURAS_SEGUIDAS) cambiarEstado(Estado::ALARMA);
      break;

    case Estado::ALARMA:
      if (rs >= rsAire * RELACION_NORMAL) cambiarEstado(Estado::NORMAL);
      break;
  }
}

// 0 = aire limpio, 100 = umbral de alarma, -1 = sin calibrar.
int nivel() {
  if (rsAire <= 0) return -1;
  const float relacion = calcularRs(lectura) / rsAire;
  return max(0, (int)lroundf((1 - relacion) / (1 - RELACION_ALARMA) * 100));
}

// Un encabezado propio impide que otra pagina web dispare acciones en la placa.
bool pedidoValido() {
  if (server.header("X-Detector") == "1") return true;
  server.send(403, "text/plain", "Pedido no permitido");
  return false;
}

void configurarServidor() {
  server.collectHeaders("X-Detector");
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html; charset=utf-8", PAGINA); });
  server.on("/estado", HTTP_GET, [] {
    char json[224];
    snprintf(json, sizeof(json),
             "{\"estado\":\"%s\",\"lectura\":%d,\"maximo\":%d,\"nivel\":%d,\"aviso\":\"%s\"}",
             NOMBRES[(int)estado], lectura, maximo, nivel(), aviso);
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
  });
  server.on("/calibrar", HTTP_POST, [] {
    if (!pedidoValido()) return;
    if (estado != Estado::SIN_CALIBRAR && estado != Estado::NORMAL && estado != Estado::ALARMA) {
      server.send(409, "text/plain", "Ahora no se puede calibrar.");
      return;
    }
    iniciarCalibracion();
    server.send(200, "text/plain", "Calibrando.");
  });
  server.on("/reiniciar-maximo", HTTP_POST, [] {
    if (!pedidoValido()) return;
    maximo = 0;
    server.send(200, "text/plain", "Maximo reiniciado.");
  });
  server.on("/wifi", HTTP_POST, [] {
    if (!pedidoValido()) return;
    abrirPortal = true;
    server.send(200, "text/plain",
                String("Conectate a la red ") + redConfig + " y abri 192.168.4.1");
  });
}

// El portal y la pagina usan el puerto 80: nunca estan activos a la vez.
void iniciarPortal() {
  if (servidorActivo) {
    server.stop();
    MDNS.end();
    servidorActivo = false;
  }
  wm.startConfigPortal(redConfig, CLAVE_CONFIG);
  Serial.printf("WiFi: configurar en la red %s, http://192.168.4.1\n", redConfig);
}

void atenderWifi() {
  if (abrirPortal) {
    abrirPortal = false;
    delay(200);  // deja salir la respuesta HTTP
    iniciarPortal();
  }
  if (wm.getConfigPortalActive()) {
    wm.process();
    sinWifiDesde = millis();
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    sinWifiDesde = millis();
    if (!servidorActivo) {
      WiFi.mode(WIFI_STA);
      server.begin();
      MDNS.begin("detector-gas");
      MDNS.addService("http", "tcp", 80);
      servidorActivo = true;
      Serial.printf("WiFi: conectado, http://%s\n", WiFi.localIP().toString().c_str());
    }
    server.handleClient();
    MDNS.update();
    return;
  }
  // Sin conexion: el ESP reintenta solo; si no alcanza, se reabre el portal.
  static uint32_t ultimoIntento = 0;
  if (wm.getWiFiIsSaved() && millis() - ultimoIntento >= 30000) {
    ultimoIntento = millis();
    WiFi.mode(WIFI_STA);
    WiFi.begin();
  }
  if (!wm.getWiFiIsSaved() || millis() - sinWifiDesde >= REINTENTO_WIFI_MS) iniciarPortal();
}

// El LED de la placa enciende con LOW. Alarma: parpadeo rapido.
void actualizarLed() {
  const bool encendido = estado == Estado::ALARMA && (millis() / 100) % 2 == 0;
  digitalWrite(LED_BUILTIN, encendido ? LOW : HIGH);
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.begin(115200);
  Serial.println("\nDetector de gas MQ-2 iniciado");
  EEPROM.begin(sizeof(Calibracion));
  cargarCalibracion();
  cambiarEstado(Estado::PRECALENTANDO);

  WiFi.mode(WIFI_STA);
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(redConfig, sizeof(redConfig), "gas-sensor-%02X%02X", mac[4], mac[5]);
  Serial.printf("Red de configuracion: %s\n", redConfig);
  WiFi.setAutoReconnect(true);
  wm.setDebugOutput(false);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(PORTAL_S);
  wm.setAPClientCheck(true);  // no cierra el portal con alguien conectado
  wm.setConnectTimeout(10);
  configurarServidor();
  if (!wm.autoConnect(redConfig, CLAVE_CONFIG))
    Serial.printf("WiFi: configurar en la red %s, http://192.168.4.1\n", redConfig);
  sinWifiDesde = millis();
}

void loop() {
  if (millis() - ultimaLectura >= 1000) {
    ultimaLectura = millis();
    lectura = leerSensor();
    actualizar();
    Serial.printf("%-13s lectura=%d maximo=%d nivel=%d\n", NOMBRES[(int)estado],
                  lectura, maximo, nivel());
  }
  actualizarLed();
  atenderWifi();
  delay(2);
}
