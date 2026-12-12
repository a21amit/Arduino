#include <Arduino.h>
#include <HX711_ADC.h>

// ============================================================================
// 1. PIN DEFINITIONS (Matches all your original wiring)
// ============================================================================
const int HX711_DOUT_1 = 4; // Cell 1: Drag / Back Pressure (horizontal)
const int HX711_SCK_1  = 5;
const int HX711_DOUT_2 = 6; // Cell 2: Pitch Moment (or Front Lift cell)
const int HX711_SCK_2  = 7;
const int HX711_DOUT_3 = 8; // Cell 3: Lift / Wing Moment (or Rear Lift cell)
const int HX711_SCK_3  = 9;

// ============================================================================
// 2. CALIBRATION FACTORS (ADC counts per gram from your multi-cell sketches)
// ============================================================================
const float CAL_CELL_1 = 56.36;
const float CAL_CELL_2 = 105.59;
const float CAL_CELL_3 = 57.16;

// ============================================================================
// 3. WIND TUNNEL & BALANCE CONFIGURATION (Update to match your lab setup)
// ============================================================================
// Set to 0 if Cell 1 = Drag, Cell 2 = Pitch Moment, Cell 3 = Lift
// Set to 1 if Cell 1 = Drag, and Cell 2 + Cell 3 are two vertical cells
//          where Lift = F2 + F3 and Pitch Moment = (F2 * ARM_2) - (F3 * ARM_3)
#define BALANCE_MODE 0

const float GRAMS_TO_NEWTONS = 9.81 / 1000.0;

// Moment arm distances from airfoil pivot/quarter-chord to load cell (meters)
const float MOMENT_ARM_2_M = 0.10; // Distance for Cell 2
const float MOMENT_ARM_3_M = 0.10; // Distance for Cell 3 (used in BALANCE_MODE 1)

// Subsonic wind tunnel flow & airfoil geometry (for Cl, Cd, Cm)
const float AIR_DENSITY_KGM3 = 1.225; // kg/m^3 (adjust for room temp/pressure)
const float AIRSPEED_MS      = 15.0;  // Freestream velocity V (m/s)
const float WING_CHORD_M     = 0.15;  // Airfoil chord c (m)
const float WING_SPAN_M      = 0.30;  // Airfoil span b (m)
const float WING_AREA_M2     = WING_CHORD_M * WING_SPAN_M; // Planform area S (m^2)

const unsigned long PRINT_INTERVAL_MS = 250; // Live CSV logging interval

// ============================================================================
// HX711_ADC OBJECTS & STATE
// ============================================================================
HX711_ADC LoadCell_1(HX711_DOUT_1, HX711_SCK_1);
HX711_ADC LoadCell_2(HX711_DOUT_2, HX711_SCK_2);
HX711_ADC LoadCell_3(HX711_DOUT_3, HX711_SCK_3);

bool liveStream = false;
unsigned long lastPrintTime = 0;

struct AeroData {
  float f1_N, f2_N, f3_N;
  float lift_N, drag_N, moment_Nm;
  float Cl, Cd, Cm;
};

AeroData computeAero() {
  AeroData d;
  d.f1_N = LoadCell_1.getData() * GRAMS_TO_NEWTONS;
  d.f2_N = LoadCell_2.getData() * GRAMS_TO_NEWTONS;
  d.f3_N = LoadCell_3.getData() * GRAMS_TO_NEWTONS;

#if BALANCE_MODE == 0
  // Direct 3-axis balance: Cell 1 = Drag, Cell 2 = Pitch Moment, Cell 3 = Lift
  d.drag_N    = d.f1_N;
  d.lift_N    = d.f3_N;
  d.moment_Nm = d.f2_N * MOMENT_ARM_2_M;
#else
  // Dual vertical-cell balance: Cell 1 = Drag, Cells 2 & 3 = Front/Rear vertical
  d.drag_N    = d.f1_N;
  d.lift_N    = d.f2_N + d.f3_N;
  d.moment_Nm = (d.f2_N * MOMENT_ARM_2_M) - (d.f3_N * MOMENT_ARM_3_M);
#endif

  float q = 0.5 * AIR_DENSITY_KGM3 * AIRSPEED_MS * AIRSPEED_MS; // Dynamic pressure (Pa)
  float qS = q * WING_AREA_M2;

  if (qS > 1e-6) {
    d.Cl = d.lift_N / qS;
    d.Cd = d.drag_N / qS;
    d.Cm = (WING_CHORD_M > 1e-6) ? (d.moment_Nm / (qS * WING_CHORD_M)) : 0.0;
  } else {
    d.Cl = d.Cd = d.Cm = 0.0;
  }
  return d;
}

void printHelp() {
  Serial.println(F("\n--- Subsonic Wind Tunnel Balance Commands ---"));
  Serial.println(F("  t : Tare all 3 load cells (run with wind tunnel OFF at each AoA)"));
  Serial.println(F("  r : Print one snapshot (Lift, Drag, Moment, Cl, Cd, Cm)"));
  Serial.println(F("  l : Toggle continuous CSV logging (copy-paste to Excel/MATLAB)"));
  Serial.println(F("  1 : Read Cell 1 raw mass (g) & force (N) [Drag / Back Pressure]"));
  Serial.println(F("  2 : Read Cell 2 raw mass (g) & force (N) [Pitch Moment / Front]"));
  Serial.println(F("  3 : Read Cell 3 raw mass (g) & force (N) [Lift / Rear]"));
  Serial.println(F("  h : Show this command list\n"));
}

void printSnapshot() {
  AeroData d = computeAero();
  Serial.print(F("Drag (N): "));   Serial.print(d.drag_N, 4);
  Serial.print(F(" | Lift (N): ")); Serial.print(d.lift_N, 4);
  Serial.print(F(" | Moment (N*m): ")); Serial.print(d.moment_Nm, 4);
  Serial.print(F(" || Cd: "));     Serial.print(d.Cd, 4);
  Serial.print(F(" | Cl: "));      Serial.print(d.Cl, 4);
  Serial.print(F(" | Cm: "));      Serial.println(d.Cm, 4);
}

void printCsvRow() {
  AeroData d = computeAero();
  Serial.print(millis());          Serial.print(',');
  Serial.print(d.drag_N, 4);       Serial.print(',');
  Serial.print(d.lift_N, 4);       Serial.print(',');
  Serial.print(d.moment_Nm, 4);    Serial.print(',');
  Serial.print(d.Cd, 4);           Serial.print(',');
  Serial.print(d.Cl, 4);           Serial.print(',');
  Serial.println(d.Cm, 4);
}

void setup() {
  Serial.begin(57600);
  delay(50);
  Serial.println(F("\nStarting 3-Component Subsonic Wind Tunnel Balance..."));

  LoadCell_1.begin();
  LoadCell_2.begin();
  LoadCell_3.begin();

  // Uncomment if any load cell reads negative under positive Drag / Lift / Nose-up Moment:
  // LoadCell_1.setReverseOutput();
  // LoadCell_2.setReverseOutput();
  // LoadCell_3.setReverseOutput();

  unsigned long stabilizingTime = 2000;
  boolean doTare = true;
  byte rdy1 = 0, rdy2 = 0, rdy3 = 0;

  // Fixed: wait for ALL 3 load cells (< 3, not < 2)
  while ((rdy1 + rdy2 + rdy3) < 3) {
    if (!rdy1) rdy1 = LoadCell_1.startMultiple(stabilizingTime, doTare);
    if (!rdy2) rdy2 = LoadCell_2.startMultiple(stabilizingTime, doTare);
    if (!rdy3) rdy3 = LoadCell_3.startMultiple(stabilizingTime, doTare);
  }

  if (LoadCell_1.getTareTimeoutFlag()) Serial.println(F("WARNING: Cell 1 (pins 4,5) timeout!"));
  if (LoadCell_2.getTareTimeoutFlag()) Serial.println(F("WARNING: Cell 2 (pins 6,7) timeout!"));
  if (LoadCell_3.getTareTimeoutFlag()) Serial.println(F("WARNING: Cell 3 (pins 8,9) timeout!"));

  LoadCell_1.setCalFactor(CAL_CELL_1);
  LoadCell_2.setCalFactor(CAL_CELL_2);
  LoadCell_3.setCalFactor(CAL_CELL_3);

  Serial.println(F("Startup complete."));
  printHelp();
}

void loop() {
  static bool newDataReady = false;

  // Poll all 3 cells continuously (no blocking delay!)
  if (LoadCell_1.update()) newDataReady = true;
  if (LoadCell_2.update()) newDataReady = true;
  if (LoadCell_3.update()) newDataReady = true;

  // Auto-notify when non-blocking tare finishes
  if (LoadCell_1.getTareStatus()) Serial.println(F("Tare Cell 1 complete."));
  if (LoadCell_2.getTareStatus()) Serial.println(F("Tare Cell 2 complete."));
  if (LoadCell_3.getTareStatus()) Serial.println(F("Tare Cell 3 complete."));

  // Handle Serial Monitor commands
  if (Serial.available() > 0) {
    char cmd = Serial.read();

    // Ignore newline / carriage-return characters from Serial Monitor
    if (cmd == '\n' || cmd == '\r') {
      // do nothing
    } else {
      switch (cmd) {
        case 't':
        case 'T':
          liveStream = false;
          LoadCell_1.tareNoDelay();
          LoadCell_2.tareNoDelay();
          LoadCell_3.tareNoDelay();
          Serial.println(F("Taring all 3 load cells... keep tunnel OFF."));
          break;

        case 'r':
        case 'R':
          printSnapshot();
          break;

        case 'l':
        case 'L':
          liveStream = !liveStream;
          if (liveStream) {
            Serial.println(F("Time_ms,Drag_N,Lift_N,Moment_Nm,Cd,Cl,Cm"));
            lastPrintTime = millis();
          } else {
            Serial.println(F("Live CSV logging paused."));
          }
          break;

        case '1': {
          float g = LoadCell_1.getData();
          Serial.print(F("Cell 1 (Drag): ")); Serial.print(g, 2);
          Serial.print(F(" g | ")); Serial.print(g * GRAMS_TO_NEWTONS, 4); Serial.println(F(" N"));
          break;
        }
        case '2': {
          float g = LoadCell_2.getData();
          Serial.print(F("Cell 2 (Pitch/Front): ")); Serial.print(g, 2);
          Serial.print(F(" g | ")); Serial.print(g * GRAMS_TO_NEWTONS, 4); Serial.println(F(" N"));
          break;
        }
        case '3': {
          float g = LoadCell_3.getData();
          Serial.print(F("Cell 3 (Lift/Rear): ")); Serial.print(g, 2);
          Serial.print(F(" g | ")); Serial.print(g * GRAMS_TO_NEWTONS, 4); Serial.println(F(" N"));
          break;
        }
        case 'h':
        case 'H':
          printHelp();
          break;

        default:
          Serial.println(F("Unknown command. Send 'h' for help."));
          break;
      }
    }
  }

  // Continuous CSV logging (rollover-safe)
  if (liveStream && newDataReady && (millis() - lastPrintTime >= PRINT_INTERVAL_MS)) {
    printCsvRow();
    newDataReady = false;
    lastPrintTime = millis();
  }
}
