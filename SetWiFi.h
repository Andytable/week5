
// WalkieTalkie_S3 — SetWiFi.h
// Wi-Fi provisioning portal, kept from the original esp32_love_link SetWiFi.h
// EXCEPT: the gender-selection radio and the city/citycode fields are deleted
// (weather/love leftovers — there is no screen, no weather and no love page
// in this walkie-talkie-only port). The gender radio's real job was choosing
// OwnerMode (which side of the pair this device is), so it is replaced by a
// plain "OwnerMode (0 or 1)" field in Advanced settings. It writes the SAME
// Preferences key ("gender") the original used, so a device provisioned with
// the old firmware keeps its role, and loadWiFiInfo() reads it unchanged.
// The huge city-code table (~100 KB of JS) is deleted with the city field.
// One original bug is also fixed: a dead DOMContentLoaded block called
// addEventListener on a non-existent element (would throw in the browser).
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <Preferences.h>
#include "config.h"

Preferences preferences;
String PrefSSID, PrefPassword;// 保存的WiFi信息
String pageTemplate;            // 页面模板
extern String cachedSSIDs[15];  // 声明为数组
extern int cachedSSIDCount;     // 缓存的SSID数量
extern char device_name[15];
const char* AP_NAME = "情侣对讲机";//Web配网模式下的AP-wifi名字


//暂时存储wifi账号密码
struct WiFi_Info {
  char ssid[32];
  char password[64];
};
char sta_ssid[32] = {0};
char sta_password[64] = {0};

// 动态生成SSID选项
String generateSSIDOptions() {
  String options;
  for(int i=0; i<cachedSSIDCount; i++) {
    options += "<option value=\"" + cachedSSIDs[i] + "\">";
  }
  return options;
}

const char* page_header = R"raw(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta http-equiv="X-UA-Compatible" content="IE=edge">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>网络配置</title>
    <link rel="stylesheet" href="style.css">
</head>
<body>
    <form class="card" name="input" action="/" method="POST">
        <!-- WiFi 名称 -->
        <input id="wifi-name" type="text" name="ssid" autocomplete="on" 
               placeholder="WiFi名称" list="ssidList">
        <datalist id="ssidList">
            <!-- 动态插入 WiFi 名称选项 -->
)raw";

const char* page_footer = R"raw(
        </datalist>

        <!-- WiFi 密码 -->
        <input id="wifi-password" type="password" name="password" placeholder="WiFi密码">

        <!-- 设备名称 -->
        <input id="device-name" type="text" name="deviceName" placeholder="与另一半相同的设备名称" value=")raw";

const char* device_value = device_name ? device_name : "";
const char* page_footer_2 = R"raw(">


        <!-- 全局提示 -->
        <div id="tip" class="tip">请输入或选择WiFi名称</div>

        <!-- 高级设置开关 -->
        <div class="advanced-toggle" onclick="toggleAdvancedSettings()">
            <button type="button">⯆ 高级设置（小白勿改）</button>
        </div>
        
        <!-- 高级设置内容 -->
        <div class="advanced-settings" style="display:none;">
            <input type="text" name="mqtt_url" placeholder="MQTT的URL" value=")raw";
const char* mqtt_url_value = MQTT_IP ? MQTT_IP : "broker-cn.emqx.io";
const char* page_footer_3 = R"raw(">
            <input type="number" name="port" placeholder="端口号" value=")raw";
const char* page_footer_4 = R"raw(">
            <input type="text" name="mqtt_user" placeholder="MQTT用户名" value=")raw";
const char* mqtt_user_value = MQTT_USER ? MQTT_USER : "";
const char* page_footer_5 = R"raw(">
            <input type="password" name="mqtt_pass" placeholder="MQTT密码" value=")raw";
const char* mqtt_pass_value = MQTT_PASSWORD ? MQTT_PASSWORD : "";
const char* page_footer_6 = R"raw(">
            <input type="number" id="ownermode" name="ownermode" placeholder="OwnerMode (0 or 1)" min="0" max="1" value=")raw";
const char* page_footer_7 = R"raw(">
        </div>

        <!-- 保存按钮 -->
        <button id="save-button" type="submit" disabled>保存</button>
    </form>
    <script src="index.js"></script>
</body>
</html>
)raw";

// style.css
String style_css = R"x(
* {
    padding: 0;
    margin: 0;
}

body {
    width: 100vw;
    min-height: 100vh;
    display: flex;
    align-items: center;
    justify-content: center;
    font-size: 16px;
}

body::before {
    content: "";
    position: fixed;
    left: 0;
    top: 0;
    right: 0;
    bottom: 0;
    opacity: 0.3;
    z-index: 0;
    background-image:url('data:image/jpeg;base64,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');
    background-repeat: none;
    background-size: cover;
    background-position: 50% 50%;
}

.tip {
    background-color: transparent;
    color: #fff;
    text-align: center;
}

.tip.error {
    color: red;
}

button:disabled {
    background-color: lightgray;
    cursor: not-allowed;
}


.card {
    z-index: 1;
    background-color: rgba(0, 0, 0, 0.3);
    color: #fff;
    border: 0.25rem solid #fff;
    border-radius: 1rem;
    max-width: 90%;
    padding: 1rem;
    display: flex;
    flex-direction: column;
}

.card > * {
    margin: 0.75rem;
    border-radius: 2rem;
    font-size: 1.5rem;
}

input[type=text], input[type=password], .card > button {
    padding: 0.5rem 1.5rem;
    color: #fff;
    border: 0.125rem solid #fff;
    background-color: rgba(0, 0, 0, 0.5);
    -webkit-appearance: none;
    appearance: none;
}


.card > button {
    background-color: rgba(255, 255, 255, 0.5);
}

input[type=text]:focus, input[type=password]:focus, .card > button:focus {
    outline: 0.25rem solid #fff;
    outline-offset: -2px;
}

input[type=text]::placeholder, input[type=password]::placeholder {
    color: #aaa;
    text-align: right;
}

.advanced-toggle {
    margin: 15px 0;
    cursor: pointer;
    color: #666;
}

.advanced-toggle button {
    background: none;
    border: none;
    padding: 5px;
    font-size: 0.9em;
    color: #2c3e50;
    cursor: pointer;
}

.hint {
    font-size: 0.8em;
    margin-left: 8px;
}

.advanced-settings {
    border-top: 1px solid #eee;
    padding-top: 15px;
    margin-bottom: 20px;
}

.advanced-settings input {
    padding: 0.5rem 1.5rem;
    color: #fff;
    border: 0.125rem solid #fff;
    background-color: rgba(0, 0, 0, 0.5);
    -webkit-appearance: none;
    appearance: none;
    font-size: 1.5rem;
    margin-right: 0.5rem;
    border-radius: 2rem;
}

)x";


// index.js
//String index_js = R"x(
const char* index_js = R"rawliteral(

// 获取页面元素
const $tip = document.getElementById("tip");
const $wifiName = document.getElementById("wifi-name");
const $wifiPassword = document.getElementById("wifi-password");
const $deviceName = document.getElementById("device-name");
const $ownerMode = document.getElementById("ownermode");
const $saveButton = document.getElementById("save-button");
// 更新全局提示
function updateTip(message, isError = true) {
    $tip.innerText = message;
    $tip.classList.toggle("error", isError);
}
function toggleAdvancedSettings() {
            const settings = document.querySelector('.advanced-settings');
            const arrow = document.querySelector('.advanced-toggle button');
            settings.style.display = settings.style.display === 'none' ? 'block' : 'none';
            arrow.innerHTML = settings.style.display === 'none' ? '⯆ 高级设置（小白勿改）' : '⯈ 高级设置（小白勿改）';
}
function checkForm() {
    let isValid = true;

    // 检查 WiFi 名称
    const wifiName = $wifiName.value.trim();
    if (!wifiName) {
        updateTip("请输入WiFi名称");
        isValid = false;
    }

    // WiFi 密码: optional (open networks have none). The original only
    // required it when no city name was entered; the city field is gone.


    // 检查设备名称
    const deviceName = $deviceName.value.trim();
    if (!deviceName) {
        updateTip("请输入设备名称");
        isValid = false;
    } else if (!/^[a-zA-Z0-9]+$/.test(deviceName)) {
        updateTip("设备名称只能包含英文和数字");
        isValid = false;
    } else if (deviceName.length > 8) {
        updateTip("设备名称长度不能超过8个字符");
        isValid = false;
    }

    // 检查 OwnerMode: 0 or 1 (replaces the old gender radio; same role choice)
    const ownerMode = $ownerMode.value.trim();
    if (ownerMode !== "0" && ownerMode !== "1") {
        updateTip("OwnerMode 只能是 0 或 1");
        isValid = false;
    }

    // 根据验证结果更新按钮状态
    if (isValid) {
        updateTip("所有输入有效", false);
        $saveButton.disabled = false;
        $saveButton.style.backgroundColor = "green";
        $saveButton.style.cursor = "pointer";
    } else {
        $saveButton.disabled = true;
        $saveButton.style.backgroundColor = ""; // 恢复到原来的背景颜色
        $saveButton.style.cursor = "default";
    }
}

// 监听输入事件，实时验证表单
$wifiName.addEventListener("input", checkForm);
$wifiPassword.addEventListener("input", checkForm);
$deviceName.addEventListener("input", checkForm);

$ownerMode.addEventListener("input", checkForm);



)rawliteral";


const byte DNS_PORT = 53;//DNS端口号
IPAddress apIP(192, 168, 4, 1);//esp32-AP-IP地址
DNSServer dnsServer;//创建dnsServer实例
WebServer server(80);//创建WebServer
extern WiFi_Info wifi_info_list[5];  // 支持最多存储5组WiFi信息
extern const int wifi_info_count;    // 确保在此声明



void handleRoot() {
  // 动态生成SSID选项和设备名称
  String finalPage = String(page_header) + "%SSID_OPTIONS%" + page_footer;
  finalPage.replace("%SSID_OPTIONS%", generateSSIDOptions());
  std::string portStr = std::to_string(PORT);
  const char* port_value = portStr.c_str() ? portStr.c_str() : ""; 
  Serial.println("port_value:");
  Serial.println(port_value);
  Serial.println("port:");
  Serial.println(PORT);
  // 插入设备名称
  finalPage += device_value;
  finalPage += page_footer_2;
  finalPage += mqtt_url_value;
  finalPage += page_footer_3;
  finalPage += port_value;
  finalPage += page_footer_4;
  finalPage += mqtt_user_value;
  finalPage += page_footer_5;
  finalPage += mqtt_pass_value;
  finalPage += page_footer_6;
  finalPage += OwnerMode ? "1" : "0";
  finalPage += page_footer_7;

  server.send(200, "text/html", finalPage);
}


void handleStyleCss() {// style.css
  server.send(200, "text/css", style_css);
}

void handleIndexJs() {// index.js
  server.send(200, "application/javascript", index_js);
}

void handleRootPost() {
  Serial.println("handleRootPost");
  bool isFemale = 0;
  // 检查是否有 ssid 参数
  if (server.hasArg("ssid")) {
    Serial.print("got ssid:");
    strcpy(sta_ssid, server.arg("ssid").c_str());
    Serial.println(sta_ssid);
  } 
  // 检查是否有 password 参数
  if (server.hasArg("password")) {
    Serial.print("got password:");
    strcpy(sta_password, server.arg("password").c_str());
    Serial.println(sta_password);
  } 
    // 检查是否有 deviceName 参数
  if (server.hasArg("deviceName")) {
    Serial.print("got deviceName:");
    strcpy(device_name, server.arg("deviceName").c_str());
    Serial.println(device_name);
  } 
    // 检查是否有 ownermode 参数 (replaces the old gender radio; the stored
    // Preferences key stays "gender" so old provisioned devices keep their role)
  if (server.hasArg("ownermode")) {
    String ownerModeArg = server.arg("ownermode");
    isFemale = (ownerModeArg == "1");
    Serial.print("got ownermode: ");
    Serial.println(ownerModeArg);
  }
  //检查是否有 mqtt_url参数
    if (server.hasArg("mqtt_url")) {
    strcpy(MQTT_IP, server.arg("mqtt_url").c_str());
    Serial.print("got mqtturl: ");
    Serial.println(MQTT_IP);
  }
    if (server.hasArg("port")) {
    String portString = server.arg("port");
    PORT = portString.toInt();
    // 检查转换是否成功（确保值在 uint16_t 范围内）
    if (PORT > 0 && PORT <= 65535) {
        Serial.println("Port successfully assigned: " + String(PORT));
    } else {
        Serial.println("Invalid port value!");
    }
  }
    //检查是否有 mqtt_url参数
    if (server.hasArg("mqtt_user")) {
    strcpy(MQTT_USER, server.arg("mqtt_user").c_str());
    Serial.print("got mqtt_user: ");
    Serial.println(MQTT_USER);
  }
    //检查是否有 mqtt_url参数
    if (server.hasArg("mqtt_pass")) {
    strcpy(MQTT_PASSWORD, server.arg("mqtt_pass").c_str());
    Serial.print("got mqtt_pass: ");
    Serial.println(MQTT_PASSWORD);
  }
  // 保存新的 WiFi 信息到 Preferences
  preferences.begin("wifi", false);
  bool saved = false;
  for (int i = 0; i < wifi_info_count; i++) {
    if (strlen(wifi_info_list[i].ssid) == 0) {
      preferences.putString(("ssid" + String(i)).c_str(), sta_ssid);
      preferences.putString(("password" + String(i)).c_str(), sta_password);
      saved = true;
      break;
    }
  }
  
  if (!saved) {
    // 如果存储已满，则覆盖第一个
    preferences.putString("ssid0", sta_ssid);
    preferences.putString("password0", sta_password);
  }
  
  preferences.putString("devicename", device_name);
  preferences.putBool("gender", isFemale);
  preferences.putString("mqtt_ip", MQTT_IP);
  preferences.putUInt("mqtt_port", PORT);
  preferences.putString("mqtt_user", MQTT_USER);
  preferences.putString("mqtt_pass", MQTT_PASSWORD);
 
  preferences.end();

  server.send(200, "text/html", "<meta charset='UTF-8'>保存成功，情侣对讲机重启中...");
  delay(2000);

  // 重新启动设备以应用新的设置
  ESP.restart();
}


void initBasic(void){//初始化基础
  WiFi.hostname("Smart-ESP32");//设置ESP32设备名
}

void initSoftAP(void){//初始化AP模式
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  if(WiFi.softAP(AP_NAME)){
    Serial.println("ESP32 SoftAP is right");
  }
}

void initWebServer(void){//初始化WebServer
        // 将 PORT 转换为字符串

  server.on("/", HTTP_GET, handleRoot);//设置主页回调函数
  server.on("/index.js", HTTP_GET, handleIndexJs);
  server.on("/style.css", HTTP_GET, handleStyleCss);
  server.onNotFound(handleRoot);//设置无法响应的http请求的回调函数
  server.on("/", HTTP_POST, handleRootPost);//设置Post请求回调函数
  server.begin();//启动WebServer
  Serial.println("WebServer started!");
}

void initDNS(void){//初始化DNS服务器
  if(dnsServer.start(DNS_PORT, "*", apIP)){//判断将所有地址映射到esp32的ip上是否成功
    Serial.println("start dnsserver success.");
  }
  else Serial.println("start dnsserver failed.");
}


// 函数声明
void handleRoot();
void handleStyleCss();
void handleIndexJs();
void handleRootPost();
void initWebServer();