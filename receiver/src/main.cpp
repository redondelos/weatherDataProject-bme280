#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <Adafruit_BME280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>
#include <SD.h>
#include <RadioLib.h>
#include <map>
#include <vector>

// ESP32 I2C pins
#define SDA_PIN 21
#define SCL_PIN 22

void i2cScanner();

// ================================================================================================
//                                       SYMBOLS FOR BITMAPS
// ------------------------------------------------------------------------------------------------
const unsigned char waitingSymbol[] PROGMEM = {
    0x3f, 0xf0, 0x10, 0x20, 0x10, 0x20, 0x10, 0x20, 0x08, 0x40, 0x0c, 0xc0, 0x07, 0x80, 0x07, 0x80,
    0x0c, 0xc0, 0x08, 0x40, 0x10, 0x20, 0x10, 0x20, 0x10, 0x20, 0x3f, 0xf0};

// ================================================================================================

// ==============================================================
//                        LoRa RECEIVER
// --------------------------------------------------------------
// ESP32 pin configuration
#define LORA_CS 5
#define LORA_DIO0 26
#define LORA_RST 14

// Create the LoRa radio object
SX1278 radio = new Module(LORA_CS, LORA_DIO0, LORA_RST, -1);

// Function to send a simple message
String receiveMessage();

// Parse string message into variables
bool parseMessage(String message, float &temp, float &hum, float &press);

// Function to check if value is valid once parsed
bool isValidNumber(String value);
// ==============================================================

// ==============================================================
//                    SD CARD MODULE CONFIG
// --------------------------------------------------------------
// NOTE: SD Card must be in MS-DOS (FAT32) format
// --------------------------------------------------------------
// SPI pin configuration
#define SD_CS 13
#define SD_MOSI 23
#define SD_MISO 19
#define SD_SCK 18

void initializeSD();
void retrieveCardInfo();
bool sdReady = false;

// Define file path
const char *filePath = "/measurements_rtc.csv";
// Create CSV
void createCSV(const char *filePath);
// Append test data to CSV
void appendCSV(const char *filePath);
// Save sensor data to CSV
void saveToSd(unsigned long time, float t, float h, float p, const char *filePath);

// Check if card is inserted
bool isSdCardPresent();
// SD card monitoring interval
const unsigned long SD_CHECK_INTERVAL = 5000;
unsigned long lastSDCheck = 0;
// ==============================================================

// ==============================================================
//                           OLED DISPLAY
// --------------------------------------------------------------
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

void printTitles();

// Display values in OLED
void displayValues(float t, float h, float p);

// Time interval for data saving
const unsigned long INTERVAL_DATA = 10000; // ms
unsigned long lastRun_data = 0;

void setup()
{
  Serial.begin(9600);

  // Initialize SDA and SCL pins
  Wire.begin(SDA_PIN, SCL_PIN); // SDA, SCL
  // Initialize SPI bus
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);

  // =================================================
  // Initialize SD Card
  // -------------------------------------------------
  initializeSD();
  retrieveCardInfo();
  // -------------------------------------------------

  // -------------------------------------------------
  //              Initialize CSV file
  // -------------------------------------------------
  // Create csv file and headers
  createCSV(filePath);
  // -------------------------------------------------

  // -------------------------------------------------
  // Append test data to SD card
  // -------------------------------------------------
  // appendCSV(filePath);
  // -------------------------------------------------

  // Scan I2C devices
  i2cScanner();
  // =================================================

  // Initialize OLED Display

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C))
  { // Address 0x3D for 128x64
    Serial.println(F("SSD1306 allocation failed"));
    for (;;)
      ;
  }
  delay(2000);

  display.clearDisplay();
  display.setTextColor(WHITE);

  // Initialize LoRa
  Serial.println("Initializing LoRa...");

  display.setCursor(0, 0);
  display.setTextSize(1);
  display.print("LoRa initializing");
  display.display();

  // Initialize radio (ACCORDING TO RadioLib v8.0.0)
  ConfigLoRa_t config;

  config.frequency = 470000000; // 470 MHz
  config.bandwidth = 125000;    // 125 kHz
  config.spreadingFactor = 9;
  config.codingRate = 7;
  config.syncWord = 0x12;
  config.power = 10; // 10 dBm
  config.preambleLength = 8;

  int state = radio.begin(config);

  if (state == RADIOLIB_ERR_NONE)
  {
    Serial.println("LoRa initialized!");

    display.setCursor(0, 15);
    display.print("SUCCESS!");

    display.display();
  }
  else
  {
    Serial.print("Initialization failed: ");
    Serial.println(state);

    display.setCursor(0, 15);
    display.println("FAIL! - RESET");
    display.display();

    while (true)
    {
      delay(10);
    }
  };
}

void loop()
{
  display.clearDisplay();

  printTitles();

  // Check if SD card is inserted
  if (!isSdCardPresent())
  {
    display.setCursor(0, 16);
    display.print("NC");
  }
  else
  {
    display.setCursor(0, 16);
    display.print("CARD");
    // display.print("CARD");
  }

  // Parse message
  String message = receiveMessage();

  if (message.length() > 0)
  {
    float myTemp, myHumidity, myPressure;

    if (parseMessage(message, myTemp, myHumidity, myPressure))
    {
      // All three values are now available here.

      // Print in OLED
      displayValues(myTemp, myHumidity, myPressure);

      // Save data to SD card every 10 seconds
      if (millis() - lastRun_data >= INTERVAL_DATA)
      {
        lastRun_data = millis();

        // Save data to SD Card
        if (sdReady)
        {
          saveToSd(millis(), myTemp, myHumidity, myPressure, filePath);
        }
        else
        {
          Serial.println("Measurement not saved: SD or RTC unavailable.");
        }
      }
    }
  }

  // displayValues(parseMessage);

  display.display();
}

void printTitles()
{
  display.drawLine(0, 14, 128, 14, WHITE);
  display.setCursor(10, 56);
  display.print("Humidity: ");

  display.drawLine(0, 32, 128, 32, WHITE);

  display.drawLine(63, 32, 63, 54, WHITE);

  display.drawLine(0, 54, 128, 54, WHITE);
}

String receiveMessage()
{
  String receivedMessage;

  int state = radio.receive(receivedMessage);

  if (state == RADIOLIB_ERR_NONE)
  {

    Serial.println();
    Serial.print("Received message: ");
    Serial.println(receivedMessage);

    Serial.print("RSSI: ");
    Serial.println(radio.getRSSI());

    Serial.print("SNR: ");
    Serial.println(radio.getSNR());

    Serial.print("TX: ");
    Serial.println(receivedMessage);

    display.setCursor(15, 0);
    display.print(" Data received!");

    // RESPONSE
    int txState = radio.transmit("Wave Back");

    if (txState == RADIOLIB_ERR_NONE)
    {
      Serial.println("Response transmitted!");
    }
  }
  else if (state != RADIOLIB_ERR_RX_TIMEOUT)
  {

    Serial.print("Receive failed: ");
    Serial.println(state);
  }
  else if (state != RADIOLIB_ERR_NONE)
  {
    display.setCursor(15, 0);
    display.print(" Waiting...");
    display.drawBitmap(80, 0, waitingSymbol, 14, 14, WHITE);
  };

  return receivedMessage;
}

bool parseMessage(String message, float &temp, float &hum, float &press)
{
  // Find the beginning of each field
  int tStart = message.indexOf("T=");
  int hStart = message.indexOf("H=");
  int pStart = message.indexOf("P=");

  // Check that all labels exist
  if (tStart < 0 || hStart < 0 || pStart < 0)
  {
    Serial.println("Invalid message!");
    return false;
  }

  // Find the ending positions
  int tEnd = message.indexOf(",", tStart);
  int hEnd = message.indexOf(",", hStart);
  // int pEnd = message.indexOf(",", pStart);
  int pEnd = message.length();

  // Check that the separators exist
  if (tEnd < 0 || hEnd < 0 || pEnd < 0)
  {
    Serial.println("Invalid message!");
    return false;
  }

  // Extract text
  String temperatureTxt = message.substring(tStart + 2, tEnd);
  String humidityTxt = message.substring(hStart + 2, hEnd);
  String pressureTxt = message.substring(pStart + 2, pEnd);

  // Validate all numerical fields
  if (!isValidNumber(temperatureTxt) ||
      !isValidNumber(humidityTxt) ||
      !isValidNumber(pressureTxt))
  {
    Serial.println("Invalid numerical data!");
    return false;
  }

  // Convert strings into floats
  float temperatureC = temperatureTxt.toFloat();
  float temperatureF = (temperatureC * 9 / 5) + 32;
  float humidity = humidityTxt.toFloat();
  float pressureHpa = pressureTxt.toFloat();
  float pressurePsi = pressureHpa * 0.01450377;

  // Validate humidity range
  if (humidity < 0 || humidity > 100)
  {
    Serial.println("Humidity out of range!");
    return false;
  }

  // Print measurements
  Serial.println("--- Parsed measurements ---");

  Serial.print("Temperature C: ");
  Serial.println(temperatureC);

  Serial.print("Temperature F: ");
  Serial.println(temperatureF);

  Serial.print("Humidity: ");
  Serial.println(humidity);

  Serial.print("Pressure hPa: ");
  Serial.println(pressureHpa);

  Serial.print("Pressure psi: ");
  Serial.println(pressurePsi);

  temp = temperatureC;
  hum = humidity;
  press = pressureHpa;
  return true;
}

// This function makes sure there are no extra decimal points or negative signs in wrong positions
bool isValidNumber(String value)
{
  bool decimalFound = false;
  bool negativeFound = false;

  if (value.length() == 0)
  {
    return false;
  }

  for (int i = 0; i < value.length(); i++)
  {

    char character = value.charAt(i);

    if (isDigit(character))
    {
      continue;
    }

    if (character == '.')
    {

      if (decimalFound)
      {
        return false;
      }

      decimalFound = true;
    }

    else if (character == '-')
    {

      if (i != 0 || negativeFound)
      {
        return false;
      }

      negativeFound = true;
    }

    else
    {
      return false;
    }
  }

  if (value == "-" || value == "." || value == "-.")
  {
    return false;
  }

  return true;
}

void displayValues(float t, float h, float p)
{
  display.setCursor(65, 56);
  display.print(h);
  display.print(" %");

  display.setTextSize(1);
  display.setCursor(0, 35);
  display.print(t);
  display.write(247);
  display.print("C");

  display.setCursor(65, 35);
  display.print((t * 9 / 5) + 32);
  display.write(247);
  display.print("F");

  display.setTextSize(1);

  display.setCursor(0, 45);
  // display.print("P: ");
  display.print(p);
  display.print("hPa");
  display.setCursor(65, 45);
  // display.print("P: ");
  display.print(p * 0.01450377);
  display.print("psi");
}

void initializeSD()
{
  // SD CARD MODULE CONFIG
  Serial.println("\n--- SD CARD DIAGNOSTICS ---");
  // Initialize SD card at a conservative SPI frequency (1 MHz)
  if (!SD.begin(SD_CS, SPI, 1000000))
  {

    Serial.println("ERROR: SD card initialization failed!");
    sdReady = false;

    // Check whether a card was detected
    if (SD.cardType() == CARD_NONE)
    {
      Serial.println("No SD card detected.");
    }

    return;
  }

  Serial.println("SUCCESS: SD card initialized!");
  sdReady = true;
}

void retrieveCardInfo()
{
  // Retrieve card information
  uint8_t cardType = SD.cardType();

  Serial.print("Card type: ");

  if (cardType == CARD_MMC)
  {
    Serial.println("MMC");
  }
  else if (cardType == CARD_SD)
  {
    Serial.println("SDSC");
  }
  else if (cardType == CARD_SDHC)
  {
    Serial.println("SDHC / SDXC");
  }
  else
  {
    Serial.println("Unknown");
  }

  uint64_t cardSize = SD.cardSize() / (1024 * 1024);

  Serial.print("Card capacity: ");
  Serial.print(cardSize);
  Serial.println(" MB");
}

void createCSV(const char *filePath)
{
  if (sdReady)
  {
    // Create file and write headers if it doesn't exist
    if (!SD.exists(filePath))
    {
      File file = SD.open(filePath, FILE_WRITE);

      if (!file)
      {
        Serial.println("Error creating CSV file!");
        sdReady = false;
        return;
      }

      Serial.println("Creating CSV file...");

      file.println("Time,Temperature_C,Humidity_pct,Pressure_hPa");

      file.close();

      Serial.println("CSV headers written successfully!");
    }
    Serial.println("CSV file already exists");
  }
}

void appendCSV(const char *filePath)
{
  // Open file to append test measurements
  File file = SD.open(filePath, FILE_APPEND);

  if (!file)
  {
    Serial.println("Error opening CSV file!");
    return;
  }

  Serial.println("Writing test measurements...");

  // Test measurement 1
  file.println("1000,24.5,55.2,1012.4");

  // Test measurement 2
  file.println("2000,24.6,55.1,1012.5");

  // Test measurement 3
  file.println("3000,24.7,55.3,1012.3");

  // Close file
  file.close();

  Serial.println("Measurements saved successfully!");
  // -------------------------------------------------
}

void saveToSd(unsigned long time, float t, float h, float p, const char *filePath)
{
  // Open file to append test measurements
  File file = SD.open(filePath, FILE_APPEND);

  if (!file)
  {
    Serial.println("Error opening CSV file!");

    sdReady = false;
    SD.end();

    return;
  }

  // file.print(getDateTime());
  file.print(time);
  file.print(",");
  file.print(t, 2);
  file.print(",");
  file.print(h, 2);
  file.print(",");
  file.println(p, 2);

  file.close();

  Serial.println("Measurement saved to SD card.");
}

void i2cScanner()
{
  Serial.println();
  Serial.println("--- I2C SCANNER ---");
  Serial.println("Scanning I2C devices...");

  byte devicesFound = 0;

  // Scan all possible I2C addresses
  for (byte address = 1; address < 127; address++)
  {

    Wire.beginTransmission(address);

    byte error = Wire.endTransmission();

    if (error == 0)
    {
      Serial.print("Device found at address: 0x");

      if (address < 16)
      {
        Serial.print("0");
      }

      Serial.println(address, HEX);

      devicesFound++;
    }
  }

  Serial.println();

  if (devicesFound == 0)
  {
    Serial.println("No I2C devices found.");
  }
  else
  {
    Serial.print("Total devices found: ");
    Serial.println(devicesFound);
  }
}

bool isSdCardPresent()
{
  // Don't check the SD card on every loop iteration
  if (millis() - lastSDCheck < SD_CHECK_INTERVAL)
  {
    return sdReady;
  }

  lastSDCheck = millis();

  if (sdReady)
  {
    // 1. Try opening the root directory to see if the mounted card is still there
    File root = SD.open("/");
    if (root)
    {
      root.close();
      return true; // Card is still inserted; do NOT call SD.end()
    }

    Serial.println("SD card disconnected!");

    SD.end();
    sdReady = false;
  }

  // If the card was unavailable, attempt reconnection
  Serial.println("Attempting SD card reconnection...");

  if (SD.begin(SD_CS, SPI, 1000000))
  {
    Serial.println("SD card reconnected!");
    sdReady = true;
    return true;
  }

  Serial.println("SD card still unavailable.");

  return false;
}
