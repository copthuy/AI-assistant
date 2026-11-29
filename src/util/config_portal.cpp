#include "config_portal.h"

#include "credentials.h"

#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <ArduinoJson.h>

static WebServer server(80);
static DNSServer dnsServer;
static bool running = false;

static String htmlEscape(const String& in) {
    String out;
    out.reserve(in.length());
    for (size_t i = 0; i < in.length(); ++i) {
        const char c = in[i];
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
        }
    }
    return out;
}

static String setupPage(const String& error = "") {
    String currentSsid = htmlEscape(credentialsWifiSsid());
    const bool hasKey = credentialsHaveApiKey();

    String page = R"HTML(<!doctype html>
<html lang="vi"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gemini ESP32 Setup</title>
<style>
:root{color-scheme:light}
*{box-sizing:border-box}
body{font-family:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Arial,sans-serif;background:#f8fafc;color:#0f172a;margin:0;padding:20px;font-size:14px;line-height:1.5}
main{max-width:520px;margin:auto;background:#ffffff;border:1px solid #e2e8f0;border-radius:14px;padding:20px;box-shadow:0 8px 24px rgba(15,23,42,.06)}
h1{font-size:1.25rem;line-height:1.75rem;margin:0 0 4px;color:#0f172a;font-weight:700}
p{color:#475569;font-size:.875rem;line-height:1.5;margin:4px 0}
label{display:block;margin:14px 0 5px;font-weight:600;color:#334155;font-size:.8125rem}
input,select{width:100%;padding:9px 11px;border-radius:8px;border:1px solid #cbd5e1;background:#ffffff;color:#0f172a;font-size:.875rem;line-height:1.25rem}
input:focus,select:focus{outline:2px solid #bbf7d0;border-color:#16a34a}
button{width:100%;margin-top:18px;padding:10px;border:0;border-radius:8px;background:#16a34a;color:#ffffff;font-weight:600;font-size:.875rem;cursor:pointer}
button.secondary{width:auto;margin:0;padding:8px 12px;background:#e2e8f0;color:#0f172a;font-weight:500;font-size:.8125rem}
button.danger{margin-top:10px;background:#fef2f2;color:#991b1b;border:1px solid #fecaca}
.row{display:flex;gap:8px;align-items:end;margin-top:6px}
.row>div{flex:1}
.note{font-size:.8125rem;margin-top:16px;padding:10px;background:#f8fafc;border:1px solid #e2e8f0;border-radius:8px;color:#475569}
.err{font-size:.8125rem;background:#fef2f2;color:#991b1b;border:1px solid #fecaca;padding:9px;border-radius:8px;margin-top:10px}
code{color:#b45309;background:#fef3c7;padding:1px 5px;border-radius:4px;font-size:.8125rem}
small{color:#64748b;font-size:.75rem}
</style></head><body><main>
<h1>Cấu hình Gemini ESP32</h1>
<p>Chọn Wi-Fi 2.4 GHz từ danh sách. Thông tin được lưu trong NVS trên ESP32.</p>
%ERROR%
<form method="post" action="/save">
<label for="ssid">Mạng Wi-Fi</label>
<div class="row">
  <div><select id="ssid" name="ssid" data-saved="%SSID%" required><option value="">Đang quét mạng Wi-Fi...</option></select></div>
  <button class="secondary" type="button" onclick="scanWifi()">Quét lại</button>
</div>
<small id="scanState">Đang quét mạng Wi-Fi...</small>

<label for="pass">WiFi password</label>
<input id="pass" name="pass" type="password" autocomplete="off">
<small>Để trống để giữ mật khẩu cũ nếu SSID không đổi.</small>

<label for="key">Gemini API key</label>
<input id="key" name="key" type="password" placeholder="%KEYHINT%" autocomplete="off">
<small>Để trống để giữ API key đã lưu.</small>

<button type="submit">Lưu và khởi động lại</button>
</form>
<form method="post" action="/erase" onsubmit="return confirm('Xóa toàn bộ Wi-Fi và API key đã lưu?');">
<button class="secondary danger" type="submit">Xóa toàn bộ cấu hình</button>
</form>
<div class="note">
<p><strong>AP:</strong> <code>Gemini-Setup</code> (mạng mở, không mật khẩu)<br><strong>Địa chỉ:</strong> <code>http://192.168.4.1/</code></p>
<p>API key được lưu dạng văn bản trong NVS. Không dùng thiết bị này cho môi trường không tin cậy.</p>
</div>
</main>
<script>
const ssidSelect=document.getElementById('ssid');
const scanState=document.getElementById('scanState');
const savedSsid=(ssidSelect.dataset.saved||'').trim();

function resetSelect(text){
  ssidSelect.innerHTML='';
  const opt=document.createElement('option');
  opt.value='';
  opt.textContent=text;
  ssidSelect.appendChild(opt);
}

function addOption(name,label){
  const opt=document.createElement('option');
  opt.value=name;
  opt.textContent=label;
  if(name===savedSsid) opt.selected=true;
  ssidSelect.appendChild(opt);
}

function showSavedOnly(){
  resetSelect('Không tìm thấy mạng');
  if(savedSsid) addOption(savedSsid,savedSsid+' (đã lưu)');
}

async function scanWifi(){
  resetSelect('Đang quét mạng Wi-Fi...');
  scanState.textContent='Đang quét mạng Wi-Fi...';
  try{
    const r=await fetch('/scan',{cache:'no-store'});
    if(!r.ok) throw new Error('HTTP '+r.status);
    const data=await r.json();
    if(!Array.isArray(data)) throw new Error('bad response');
    // Merge duplicate SSIDs (mesh / multiple APs) keeping the strongest signal.
    const best=new Map();
    for(const ap of data){
      if(!ap||!ap.ssid) continue;
      const rssi=ap.rssi||-127;
      if(!best.has(ap.ssid)||rssi>best.get(ap.ssid)) best.set(ap.ssid,rssi);
    }
    if(best.size===0){
      showSavedOnly();
      scanState.textContent='Không tìm thấy mạng. Thử bấm Quét lại.';
      return;
    }
    resetSelect('Chọn mạng Wi-Fi...');
    const names=Array.from(best.keys()).sort((a,b)=>best.get(b)-best.get(a));
    let foundSaved=false;
    for(const name of names){
      addOption(name,name+' ('+best.get(name)+' dBm)');
      if(name===savedSsid) foundSaved=true;
    }
    // Keep the current network selectable even if it is hidden or out of range.
    if(savedSsid&&!foundSaved) addOption(savedSsid,savedSsid+' (đã lưu)');
    scanState.textContent='Tìm thấy '+names.length+' mạng.';
  }catch(e){
    showSavedOnly();
    scanState.textContent='Không quét được Wi-Fi. Thử bấm Quét lại.';
  }
}
scanWifi();
</script>
</body></html>)HTML";

    page.replace("%SSID%", currentSsid);
    page.replace("%KEYHINT%", hasKey ? "Đã lưu key - nhập key mới để thay đổi" : "AIza...");
    page.replace("%ERROR%", error.length() ? "<div class=\"err\">" + error + "</div>" : "");
    return page;
}

static void handleScan() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();

    WiFi.scanDelete();
    const int count = WiFi.scanNetworks(false, true);
    if (count > 0) {
        for (int i = 0; i < count; ++i) {
            const String ssid = WiFi.SSID(i);
            if (ssid.length() == 0) {
                continue;
            }
            JsonObject ap = arr.add<JsonObject>();
            ap["ssid"] = ssid;
            ap["rssi"] = WiFi.RSSI(i);
        }
    }
    WiFi.scanDelete();

    String out;
    serializeJson(doc, out);
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json; charset=utf-8", out);
}

static void handleRoot() {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html; charset=utf-8", setupPage());
}

static void handleSave() {
    String ssid = server.arg("ssid");
    String password = server.arg("pass");
    String key = server.arg("key");
    const String tz = credentialsTimezone();
    ssid.trim();
    key.trim();
    if (password.length() == 0 && ssid == credentialsWifiSsid()) {
        // Keep the existing Wi-Fi password when only the API key is being
        // changed. A changed SSID requires the new password.
        password = credentialsWifiPassword();
    }
    if (key.length() == 0) {
        key = credentialsGeminiApiKey();
    }

    if (ssid.length() == 0 || key.length() == 0) {
        server.send(200, "text/html; charset=utf-8",
                    setupPage("SSID và Gemini API key không được để trống."));
        return;
    }

    if (!credentialsSave(ssid, password, key, tz)) {
        server.send(500, "text/html; charset=utf-8",
                    setupPage("Không ghi được cấu hình vào NVS."));
        return;
    }

    String page = R"HTML(<!doctype html><html lang="vi"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Đã lưu</title>
<style>body{font-family:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Arial,sans-serif;background:#f8fafc;color:#0f172a;padding:24px;text-align:center;font-size:14px;line-height:1.5}
main{max-width:480px;margin:auto;background:#ffffff;border:1px solid #e2e8f0;padding:24px;border-radius:14px;box-shadow:0 8px 24px rgba(15,23,42,.06)}
h1{color:#16a34a;font-size:1.25rem;margin:0 0 6px}p{color:#475569;font-size:.875rem}code{color:#b45309;background:#fef3c7;padding:1px 5px;border-radius:4px;font-size:.8125rem}</style></head><body><main>
<h1>Đã lưu cấu hình</h1>
<p>ESP32 sẽ khởi động lại và kết nối Wi-Fi.</p>
<p>Nếu không kết nối được, hãy vào lại <code>Gemini-Setup</code>.</p>
</main></body></html>)HTML";
    server.send(200, "text/html; charset=utf-8", page);
    delay(1500);
    ESP.restart();
}

static void handleErase() {
    credentialsClear();
    String page = R"HTML(<!doctype html><html lang="vi"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Đã xóa</title>
<style>body{font-family:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Arial,sans-serif;background:#f8fafc;color:#0f172a;padding:24px;text-align:center;font-size:14px;line-height:1.5}
main{max-width:480px;margin:auto;background:#ffffff;border:1px solid #e2e8f0;padding:24px;border-radius:14px;box-shadow:0 8px 24px rgba(15,23,42,.06)}
h1{color:#dc2626;font-size:1.25rem;margin:0 0 6px}p{color:#475569;font-size:.875rem}</style></head><body><main>
<h1>Đã xóa cấu hình</h1>
<p>ESP32 sẽ khởi động lại vào chế độ cài đặt.</p>
</main></body></html>)HTML";
    server.send(200, "text/html; charset=utf-8", page);
    delay(1200);
    ESP.restart();
}

static void handleNotFound() {
    server.sendHeader("Location", CONFIG_PORTAL_URL, true);
    server.send(302, "text/plain", "");
}

bool configPortalBegin() {
    if (running) {
        return true;
    }

    // AP_STA keeps the AP alive while scanNetworks() runs for the setup page.
    WiFi.mode(WIFI_AP_STA);
    const char* apPassword =
        CONFIG_PORTAL_PASSWORD[0] != '\0' ? CONFIG_PORTAL_PASSWORD : nullptr;
    const bool ok = WiFi.softAP(CONFIG_PORTAL_SSID, apPassword);
    if (!ok) {
        return false;
    }

    delay(200);
    const IPAddress ip = WiFi.softAPIP();
    dnsServer.start(53, "*", ip);

    server.on("/", HTTP_GET, handleRoot);
    server.on("/save", HTTP_POST, handleSave);
    server.on("/scan", HTTP_GET, handleScan);
    server.on("/erase", HTTP_POST, handleErase);
    server.onNotFound(handleNotFound);
    server.begin();

    running = true;
    return true;
}

void configPortalLoop() {
    if (!running) {
        return;
    }
    dnsServer.processNextRequest();
    server.handleClient();
}

