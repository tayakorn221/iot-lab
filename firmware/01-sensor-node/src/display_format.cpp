#include "display_format.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

const char* const LEVEL_LABELS[] = {"VERY GOOD", "GOOD", "MODERATE", "AFFECTS HEALTH", "UNHEALTHY"};

const char* linkText(LinkState s) {
  switch (s) {
    case LinkState::Online: return "ONLINE";
    case LinkState::NoBroker: return "NO BROKER";
    case LinkState::NoWifi: break;
  }
  return "NO WIFI";
}

// ต่อท้าย buf แบบไม่ล้น · คืนความยาวใหม่
size_t append(char* buf, size_t cap, size_t len, const char* s) {
  int n = snprintf(buf + len, cap - len, "%s%s", len ? " " : "", s);
  if (n < 0) return len;
  len += (size_t)n;
  return len < cap ? len : cap - 1;
}

}  // namespace

int pmLevel(int pm25) {
  if (pm25 < 0) return -1;
  if (pm25 <= 15) return 0;
  if (pm25 <= 25) return 1;
  if (pm25 * 2 <= 75) return 2;  // ≤ 37.5 โดยไม่ใช้ทศนิยม
  if (pm25 <= 75) return 3;
  return 4;
}

const char* pmLevelLabel(int level) {
  if (level < 0 || level > 4) return "";
  return LEVEL_LABELS[level];
}

void buildScreen(const ScreenInput& in, ScreenText& out) {
  // หัวจอ: ชื่อโหนดชิดซ้าย สถานะเน็ตชิดขวา · ชื่อยาวเกินถูกตัด ไม่ดันสถานะตกจอ
  const char* link = linkText(in.link);
  int room = (int)SCREEN_COLS - (int)strlen(link) - 1;
  snprintf(out.header, sizeof out.header, "%-*.*s %s", room, room, in.deviceId ? in.deviceId : "", link);

  const Telemetry* t = in.t;
  int pm = (t && t->pm25_ugm3 >= 0) ? t->pm25_ugm3 : -1;
  out.level = pmLevel(pm);
  if (pm < 0) {
    snprintf(out.pm, sizeof out.pm, "--");
  } else {
    snprintf(out.pm, sizeof out.pm, "%d", pm > 999 ? 999 : pm);
  }

  // บรรทัดใต้ตัวเลข: มีค่าก็บอกระดับ · ไม่มีค่าก็บอกว่าทำไม
  if (t == nullptr) {
    snprintf(out.note, sizeof out.note, "STARTING...");
  } else if (pm >= 0) {
    snprintf(out.note, sizeof out.note, "%s", pmLevelLabel(out.level));
  } else {
    switch (in.pms) {
      case PmsState::Absent: snprintf(out.note, sizeof out.note, "NO PM SENSOR"); break;
      case PmsState::Lost: snprintf(out.note, sizeof out.note, "PM SENSOR LOST"); break;
      case PmsState::Warming:
        snprintf(out.note, sizeof out.note, "WARM-UP %lus", (unsigned long)in.warmupLeftS);
        break;
      case PmsState::Ok: snprintf(out.note, sizeof out.note, "WAITING FOR PM"); break;
    }
  }

  // บรรทัดล่าง: อุณหภูมิ ความชื้น ความกด · ตัวไหนอ่านไม่ได้ขึ้น --
  out.env[0] = '\0';
  if (t == nullptr) return;
  if (isnan(t->temp_c) && isnan(t->rh_pct) && isnan(t->pres_hpa)) {
    snprintf(out.env, sizeof out.env, "NO BME280");
    return;
  }
  char part[12];
  size_t len = 0;
  if (isnan(t->temp_c)) snprintf(part, sizeof part, "--\xF7" "C");
  else snprintf(part, sizeof part, "%.1f\xF7" "C", (double)t->temp_c);
  len = append(out.env, sizeof out.env, len, part);
  if (isnan(t->rh_pct)) snprintf(part, sizeof part, "--%%");
  else snprintf(part, sizeof part, "%.0f%%", (double)t->rh_pct);
  len = append(out.env, sizeof out.env, len, part);
  if (isnan(t->pres_hpa)) snprintf(part, sizeof part, "--hPa");
  else snprintf(part, sizeof part, "%.0fhPa", (double)t->pres_hpa);
  append(out.env, sizeof out.env, len, part);
}
