#include "translationmanager.h"
#include <QApplication>
#include <QLocale>

TranslationManager::TranslationManager(QObject *parent)
    : QObject(parent)
{
    loadChinese();
    loadEnglish();
    setLanguage(Auto);
}

TranslationManager *TranslationManager::instance()
{
    static TranslationManager *inst = new TranslationManager(qApp);
    return inst;
}

void TranslationManager::setLanguage(Language lang)
{
    m_language = lang;
    if (lang == Chinese) {
        m_currentMap = m_zhMap;
        m_effective = Chinese;
    } else if (lang == English) {
        m_currentMap = m_enMap;
        m_effective = English;
    } else {
        setLanguageByLocale(QLocale::system());
    }

    QLocale newLocale = (m_effective == Chinese) ? QLocale::Chinese : QLocale::English;
    QLocale::setDefault(newLocale);

    emit languageChanged();
}

void TranslationManager::setLanguageByLocale(const QLocale &locale)
{
    QString lang = locale.name().left(2).toLower();
    if (lang == "zh") {
        m_currentMap = m_zhMap;
        m_effective = Chinese;
    } else {
        m_currentMap = m_enMap;
        m_effective = English;
    }
}

TranslationManager::Language TranslationManager::effectiveLanguage() const
{
    return m_effective;
}

QString TranslationManager::languageName(Language lang) const
{
    switch (lang) {
    case Chinese: return "Chinese";
    case English: return "English";
    default: return "Auto";
    }
}

QString TranslationManager::translate(const QString &key) const
{
    return m_currentMap.value(key, key);
}

void TranslationManager::loadChinese()
{
    m_zhMap["AppTitle"] = QString::fromUtf8("Qt 硬件温度监控器");
    m_zhMap["Start"] = QString::fromUtf8("开始监控");
    m_zhMap["Stop"] = QString::fromUtf8("停止监控");
    m_zhMap["Export"] = QString::fromUtf8("导出数据");
    m_zhMap["Settings"] = QString::fromUtf8("设置");
    m_zhMap["Alarms"] = QString::fromUtf8("告警阈值");
    m_zhMap["ResetZoom"] = QString::fromUtf8("重置缩放");
    m_zhMap["Log"] = QString::fromUtf8("记录日志");
    m_zhMap["StartRemote"] = QString::fromUtf8("启动远程同步");
    m_zhMap["StopRemote"] = QString::fromUtf8("停止远程同步");
    m_zhMap["StartRemoteSync"] = QString::fromUtf8("启动远程同步");
    m_zhMap["StopRemoteSync"] = QString::fromUtf8("停止远程同步");
    m_zhMap["RemoteStatus"] = QString::fromUtf8("远程同步");
    m_zhMap["RemoteStarted"] = QString::fromUtf8("已启动");
    m_zhMap["RemoteStopped"] = QString::fromUtf8("已停止");
    m_zhMap["RemoteSyncStarted"] = QString::fromUtf8("已启动");
    m_zhMap["RemoteSyncStopped"] = QString::fromUtf8("已停止");
    m_zhMap["RemoteCollectStarted"] = QString::fromUtf8("已启动");
    m_zhMap["RemoteCollectStopped"] = QString::fromUtf8("已停止");
    m_zhMap["SelectSensor"] = QString::fromUtf8("选中传感器");
    m_zhMap["TimeWindow"] = QString::fromUtf8("时间窗口");
    m_zhMap["DisplayRange"] = QString::fromUtf8("显示范围");
    m_zhMap["DataWindow"] = QString::fromUtf8("数据窗口");
    m_zhMap["UpdateInterval"] = QString::fromUtf8("更新间隔");
    m_zhMap["RecordStart"] = QString::fromUtf8("开始记录");
    m_zhMap["Runtime"] = QString::fromUtf8("运行时间");
    m_zhMap["AlarmStatus"] = QString::fromUtf8("告警");
    m_zhMap["Sensor"] = QString::fromUtf8("传感器");
    m_zhMap["Current"] = QString::fromUtf8("当前");
    m_zhMap["Min"] = QString::fromUtf8("最小");
    m_zhMap["Max"] = QString::fromUtf8("最大");
    m_zhMap["Avg"] = QString::fromUtf8("平均");
    m_zhMap["Color"] = QString::fromUtf8("颜色");
    m_zhMap["SensorList"] = QString::fromUtf8("传感器列表");
    m_zhMap["Control"] = QString::fromUtf8("控制");
    m_zhMap["RealTimeConfig"] = QString::fromUtf8("实时配置");
    m_zhMap["Temp"] = QString::fromUtf8("温度");
    m_zhMap["Time"] = QString::fromUtf8("时间");
    m_zhMap["TempUnit"] = QString::fromUtf8("°C");
    m_zhMap["TimeUnit"] = QString::fromUtf8("秒");
    m_zhMap["NoData"] = QString::fromUtf8("无数据");
    m_zhMap["NoSensorSelected"] = QString::fromUtf8("未选择传感器");
    m_zhMap["Language"] = QString::fromUtf8("语言");
    m_zhMap["Theme"] = QString::fromUtf8("主题");
    m_zhMap["Celsius"] = QString::fromUtf8("摄氏度 (°C)");
    m_zhMap["Fahrenheit"] = QString::fromUtf8("华氏度 (°F)");
    m_zhMap["Light"] = QString::fromUtf8("浅色");
    m_zhMap["Dark"] = QString::fromUtf8("深色");
    m_zhMap["FollowSystem"] = QString::fromUtf8("跟随系统");
    m_zhMap["RemoteSync"] = QString::fromUtf8("远程同步");
    m_zhMap["RemoteSyncSettings"] = QString::fromUtf8("远程同步设置");
    m_zhMap["TargetURL"] = QString::fromUtf8("目标 URL");
    m_zhMap["SensorsRefreshed"] = QString::fromUtf8("传感器已刷新");
    m_zhMap["RemoteHostRefreshed"] = QString::fromUtf8("远程主机已刷新");
    m_zhMap["RemoteHostRemoved"] = QString::fromUtf8("远程主机已移除");
    m_zhMap["RefreshSensors"] = QString::fromUtf8("刷新传感器");
    m_zhMap["RefreshRemoteHost"] = QString::fromUtf8("刷新远程主机");
    m_zhMap["RemoveRemoteHost"] = QString::fromUtf8("移除远程主机");
    m_zhMap["RemoteCollect"] = QString::fromUtf8("远程收集");
    m_zhMap["RemoteCollectSettings"] = QString::fromUtf8("远程收集设置");
    m_zhMap["RemoteCollectListenFailed"] = QString::fromUtf8("无法启动远程收集服务器,端口可能被占用:");
    m_zhMap["StartRemoteCollect"] = QString::fromUtf8("启动远程收集");
    m_zhMap["StopRemoteCollect"] = QString::fromUtf8("停止远程收集");
    m_zhMap["ListenPort"] = QString::fromUtf8("监听端口");
    m_zhMap["IPAllowlist"] = QString::fromUtf8("IP 白名单");
    m_zhMap["AllowlistPlaceholder"] = QString::fromUtf8("留空允许全部,如 192.168.1.10, 10.0.0.0/24");
    m_zhMap["AllowlistHint"] = QString::fromUtf8("支持单个 IP 或 CIDR 网段,用逗号或空格分隔。留空表示允许所有主机。");
    m_zhMap["EndpointPath"] = QString::fromUtf8("收集接口路径");
    m_zhMap["GroupLocal"] = QString::fromUtf8("本地设备");
    m_zhMap["GroupRemote"] = QString::fromUtf8("远程主机");
    m_zhMap["UnitChangedCleared"] = QString::fromUtf8("温度单位已切换,历史数据已清空,正在重新采集...");
    m_zhMap["SendInterval"] = QString::fromUtf8("发送间隔");
    m_zhMap["SelectSensors"] = QString::fromUtf8("选择要发送的传感器");
    m_zhMap["SelectCurve"] = QString::fromUtf8("选中曲线");
    m_zhMap["ChangeColor"] = QString::fromUtf8("修改曲线颜色...");
    m_zhMap["ResetColor"] = QString::fromUtf8("重置曲线颜色");
    m_zhMap["All"] = QString::fromUtf8("全部");
    m_zhMap["ShowAll"] = QString::fromUtf8("全部显示");
    m_zhMap["HideAll"] = QString::fromUtf8("全部隐藏");
    m_zhMap["Ready"] = QString::fromUtf8("就绪");
    m_zhMap["SensorCount"] = QString::fromUtf8("传感器数");
    m_zhMap["AlarmNormal"] = QString::fromUtf8("正常");
    m_zhMap["AlarmNotSet"] = QString::fromUtf8("未设置");
    m_zhMap["File"] = QString::fromUtf8("文件");
    m_zhMap["View"] = QString::fromUtf8("视图");
    m_zhMap["Tools"] = QString::fromUtf8("工具");
    m_zhMap["Help"] = QString::fromUtf8("帮助");
    m_zhMap["Exit"] = QString::fromUtf8("退出");
    m_zhMap["About"] = QString::fromUtf8("关于");
    m_zhMap["AboutText"] = QString::fromUtf8("基于 Qt 5 和 lm-sensors 的实时温度监控工具");
    m_zhMap["Last15Seconds"] = QString::fromUtf8("最近 15 秒");
    m_zhMap["Last30Seconds"] = QString::fromUtf8("最近 30 秒");
    m_zhMap["Last45Seconds"] = QString::fromUtf8("最近 45 秒");
    m_zhMap["Last1Minute"] = QString::fromUtf8("最近 1 分钟");
    m_zhMap["Last5Minutes"] = QString::fromUtf8("最近 5 分钟");
    m_zhMap["Last10Minutes"] = QString::fromUtf8("最近 10 分钟");
    m_zhMap["Last30Minutes"] = QString::fromUtf8("最近 30 分钟");
    m_zhMap["Last1Hour"] = QString::fromUtf8("最近 1 小时");
    m_zhMap["Last6Hours"] = QString::fromUtf8("最近 6 小时");
    m_zhMap["Last12Hours"] = QString::fromUtf8("最近 12 小时");
    m_zhMap["Last24Hours"] = QString::fromUtf8("最近 24 小时");
    m_zhMap["Last48Hours"] = QString::fromUtf8("最近 48 小时");
    m_zhMap["Minutes"] = QString::fromUtf8("分钟");
    m_zhMap["Hours"] = QString::fromUtf8("小时");
    m_zhMap["Seconds"] = QString::fromUtf8("秒");
    m_zhMap["SetTimeWindow"] = QString::fromUtf8("设置时间窗口");
    m_zhMap["DataWindowHint"] = QString::fromUtf8("设置统计表与数据保留的时间窗口。");
    m_zhMap["SelectedSensor"] = QString::fromUtf8("选中传感器");
    m_zhMap["Browse"] = QString::fromUtf8("浏览...");
    m_zhMap["OpenLogFolder"] = QString::fromUtf8("打开日志目录");
    m_zhMap["ShowMainWindow"] = QString::fromUtf8("显示主窗口");
    m_zhMap["SensorInitFail"] = QString::fromUtf8("传感器初始化失败");
    m_zhMap["SensorInitFailText"] = QString::fromUtf8("无法初始化 lm-sensors。\n请确保已安装 lm-sensors 并运行过 sensors-detect。\n本程序将以仅显示界面/模拟数据模式运行。");
    m_zhMap["NoSensor"] = QString::fromUtf8("无可用传感器");
    m_zhMap["NoSensorDetected"] = QString::fromUtf8("未检测到温度传感器");
    m_zhMap["History"] = QString::fromUtf8("历史点数");
    m_zhMap["BufferSize"] = QString::fromUtf8("内存缓冲区大小");
    m_zhMap["Tray"] = QString::fromUtf8("启用系统托盘");
    m_zhMap["StartMinimized"] = QString::fromUtf8("启动时最小化到托盘");
    m_zhMap["Image"] = QString::fromUtf8("图像");
    m_zhMap["Report"] = QString::fromUtf8("报告");
    m_zhMap["CurrentView"] = QString::fromUtf8("当前数值视图");
    m_zhMap["ClearData"] = QString::fromUtf8("清空数据");
    m_zhMap["DataCleared"] = QString::fromUtf8("数据已清空,正在重新采集...");
    m_zhMap["AlarmOver"] = QString::fromUtf8("超过阈值");
    m_zhMap["StopMonitoring"] = QString::fromUtf8("停止监控");
    m_zhMap["StartMonitoring"] = QString::fromUtf8("开始监控");
    m_zhMap["Version"] = QString::fromUtf8("版本");
    m_zhMap["Author"] = QString::fromUtf8("作者");
    m_zhMap["Build"] = QString::fromUtf8("构建");
    m_zhMap["CurveSelected"] = QString::fromUtf8("选中曲线: %1");
    m_zhMap["ChooseColorFor"] = QString::fromUtf8("为 %1 选择颜色");
    m_zhMap["AboutTitle"] = QString::fromUtf8("关于 QtMonitor");
    m_zhMap["AboutDescription"] = QString::fromUtf8("基于 Qt 5 和 lm-sensors 的实时温度监控工具");
    m_zhMap["AboutFeatures"] = QString::fromUtf8("功能: 实时绘图、数据导出、日志记录、告警阈值、系统托盘、远程同步");
    m_zhMap["Close"] = QString::fromUtf8("关闭");
    m_zhMap["OK"] = QString::fromUtf8("确定");
    m_zhMap["Cancel"] = QString::fromUtf8("取消");
    m_zhMap["Format"] = QString::fromUtf8("格式");
    m_zhMap["SavePath"] = QString::fromUtf8("保存路径");
    m_zhMap["TimeRange"] = QString::fromUtf8("时间范围");
    m_zhMap["AvailableRange"] = QString::fromUtf8("可用范围");
    m_zhMap["IncludeStats"] = QString::fromUtf8("包含统计信息");
    m_zhMap["EnableAlarms"] = QString::fromUtf8("启用告警");
    m_zhMap["Threshold"] = QString::fromUtf8("阈值");
    m_zhMap["SetAllTo"] = QString::fromUtf8("一键设置");
    m_zhMap["ResetAll"] = QString::fromUtf8("重置全部");
    m_zhMap["ShowAllGroup"] = QString::fromUtf8("显示全部");
    m_zhMap["HideAllGroup"] = QString::fromUtf8("隐藏全部");
    m_zhMap["SelectAll"] = QString::fromUtf8("全选");
    m_zhMap["SelectNone"] = QString::fromUtf8("全不选");
    m_zhMap["AlarmLabel"] = QString::fromUtf8("告警");
    m_zhMap["MillisecondUnit"] = QString::fromUtf8("毫秒");
    m_zhMap["SecondUnit"] = QString::fromUtf8("秒");
    m_zhMap["MegaByteUnit"] = QString::fromUtf8("兆");
    m_zhMap["FormatCSV"] = QString::fromUtf8("CSV");
    m_zhMap["FormatImage"] = QString::fromUtf8("图像");
    m_zhMap["TestSend"] = QString::fromUtf8("测试发送");
    m_zhMap["TestTriggered"] = QString::fromUtf8("已触发测试请求...");
    m_zhMap["TestSuccess"] = QString::fromUtf8("测试成功: OK");
    m_zhMap["TestFailed"] = QString::fromUtf8("测试失败: %1");
    m_zhMap["From"] = QString::fromUtf8("从");
    m_zhMap["To"] = QString::fromUtf8("到");
    m_zhMap["Auto"] = QString::fromUtf8("自动");
    m_zhMap["English"] = QString::fromUtf8("English");
    m_zhMap["Chinese"] = QString::fromUtf8("中文");
    m_zhMap["Points"] = QString::fromUtf8("点");
}

void TranslationManager::loadEnglish()
{
    m_enMap["AppTitle"] = QString::fromUtf8("QtMonitor - Hardware Temperature Monitor");
    m_enMap["Start"] = QString::fromUtf8("Start Monitoring");
    m_enMap["Stop"] = QString::fromUtf8("Stop Monitoring");
    m_enMap["Export"] = QString::fromUtf8("Export Data");
    m_enMap["Settings"] = QString::fromUtf8("Settings");
    m_enMap["Alarms"] = QString::fromUtf8("Alarm Thresholds");
    m_enMap["ResetZoom"] = QString::fromUtf8("Reset Zoom");
    m_enMap["Log"] = QString::fromUtf8("Log Data");
    m_enMap["StartRemote"] = QString::fromUtf8("Start Remote Sync");
    m_enMap["StopRemote"] = QString::fromUtf8("Stop Remote Sync");
    m_enMap["StartRemoteSync"] = QString::fromUtf8("Start Remote Sync");
    m_enMap["StopRemoteSync"] = QString::fromUtf8("Stop Remote Sync");
    m_enMap["RemoteStatus"] = QString::fromUtf8("Remote Sync");
    m_enMap["RemoteStarted"] = QString::fromUtf8("Started");
    m_enMap["RemoteStopped"] = QString::fromUtf8("Stopped");
    m_enMap["RemoteSyncStarted"] = QString::fromUtf8("Started");
    m_enMap["RemoteSyncStopped"] = QString::fromUtf8("Stopped");
    m_enMap["RemoteCollectStarted"] = QString::fromUtf8("Started");
    m_enMap["RemoteCollectStopped"] = QString::fromUtf8("Stopped");
    m_enMap["SelectSensor"] = QString::fromUtf8("Selected Sensor");
    m_enMap["TimeWindow"] = QString::fromUtf8("Time Window");
    m_enMap["DisplayRange"] = QString::fromUtf8("Display Range");
    m_enMap["DataWindow"] = QString::fromUtf8("Data Window");
    m_enMap["UpdateInterval"] = QString::fromUtf8("Update Interval");
    m_enMap["RecordStart"] = QString::fromUtf8("Recording started");
    m_enMap["Runtime"] = QString::fromUtf8("Runtime");
    m_enMap["AlarmStatus"] = QString::fromUtf8("Alarm");
    m_enMap["Sensor"] = QString::fromUtf8("Sensor");
    m_enMap["Current"] = QString::fromUtf8("Current");
    m_enMap["Min"] = QString::fromUtf8("Min");
    m_enMap["Max"] = QString::fromUtf8("Max");
    m_enMap["Avg"] = QString::fromUtf8("Avg");
    m_enMap["Color"] = QString::fromUtf8("Color");
    m_enMap["SensorList"] = QString::fromUtf8("Sensor List");
    m_enMap["Control"] = QString::fromUtf8("Control");
    m_enMap["RealTimeConfig"] = QString::fromUtf8("Real-time Config");
    m_enMap["Temp"] = QString::fromUtf8("Temperature");
    m_enMap["Time"] = QString::fromUtf8("Time");
    m_enMap["TempUnit"] = QString::fromUtf8("°C");
    m_enMap["TimeUnit"] = QString::fromUtf8("seconds");
    m_enMap["NoData"] = QString::fromUtf8("No Data");
    m_enMap["NoSensorSelected"] = QString::fromUtf8("No Sensor Selected");
    m_enMap["Language"] = QString::fromUtf8("Language");
    m_enMap["Theme"] = QString::fromUtf8("Theme");
    m_enMap["Celsius"] = QString::fromUtf8("Celsius (°C)");
    m_enMap["Fahrenheit"] = QString::fromUtf8("Fahrenheit (°F)");
    m_enMap["Light"] = QString::fromUtf8("Light");
    m_enMap["Dark"] = QString::fromUtf8("Dark");
    m_enMap["FollowSystem"] = QString::fromUtf8("Follow System");
    m_enMap["RemoteSync"] = QString::fromUtf8("Remote Sync");
    m_enMap["RemoteSyncSettings"] = QString::fromUtf8("Remote Sync Settings");
    m_enMap["TargetURL"] = QString::fromUtf8("Target URL");
    m_enMap["SensorsRefreshed"] = QString::fromUtf8("Sensors refreshed");
    m_enMap["RemoteHostRefreshed"] = QString::fromUtf8("Remote host refreshed");
    m_enMap["RemoteHostRemoved"] = QString::fromUtf8("Remote host removed");
    m_enMap["RefreshSensors"] = QString::fromUtf8("Refresh sensors");
    m_enMap["RefreshRemoteHost"] = QString::fromUtf8("Refresh remote host");
    m_enMap["RemoveRemoteHost"] = QString::fromUtf8("Remove remote host");
    m_enMap["RemoteCollect"] = QString::fromUtf8("Remote Collect");
    m_enMap["RemoteCollectSettings"] = QString::fromUtf8("Remote Collect Settings");
    m_enMap["RemoteCollectListenFailed"] = QString::fromUtf8("Cannot start remote collect server, port may already be in use:");
    m_enMap["StartRemoteCollect"] = QString::fromUtf8("Start Remote Collect");
    m_enMap["StopRemoteCollect"] = QString::fromUtf8("Stop Remote Collect");
    m_enMap["ListenPort"] = QString::fromUtf8("Listen Port");
    m_enMap["IPAllowlist"] = QString::fromUtf8("IP Allowlist");
    m_enMap["AllowlistPlaceholder"] = QString::fromUtf8("Empty = allow all, e.g. 192.168.1.10, 10.0.0.0/24");
    m_enMap["AllowlistHint"] = QString::fromUtf8("Accepts single IPs or CIDR ranges, separated by commas or spaces. Leave empty to allow all hosts.");
    m_enMap["EndpointPath"] = QString::fromUtf8("Collect Endpoint Path");
    m_enMap["GroupLocal"] = QString::fromUtf8("Local Device");
    m_enMap["GroupRemote"] = QString::fromUtf8("Remote Host");
    m_enMap["UnitChangedCleared"] = QString::fromUtf8("Temperature unit changed, history cleared, re-collecting...");
    m_enMap["SendInterval"] = QString::fromUtf8("Send Interval");
    m_enMap["SelectSensors"] = QString::fromUtf8("Select Sensors to Send");
    m_enMap["SelectCurve"] = QString::fromUtf8("Select Curve");
    m_enMap["ChangeColor"] = QString::fromUtf8("Change Curve Color...");
    m_enMap["ResetColor"] = QString::fromUtf8("Reset Curve Color");
    m_enMap["All"] = QString::fromUtf8("All");
    m_enMap["ShowAll"] = QString::fromUtf8("Show All");
    m_enMap["HideAll"] = QString::fromUtf8("Hide All");
    m_enMap["Ready"] = QString::fromUtf8("Ready");
    m_enMap["SensorCount"] = QString::fromUtf8("Sensor Count");
    m_enMap["AlarmNormal"] = QString::fromUtf8("Normal");
    m_enMap["AlarmNotSet"] = QString::fromUtf8("Not Set");
    m_enMap["File"] = QString::fromUtf8("File");
    m_enMap["View"] = QString::fromUtf8("View");
    m_enMap["Tools"] = QString::fromUtf8("Tools");
    m_enMap["Help"] = QString::fromUtf8("Help");
    m_enMap["Exit"] = QString::fromUtf8("Exit");
    m_enMap["About"] = QString::fromUtf8("About");
    m_enMap["AboutText"] = QString::fromUtf8("Real-time temperature monitoring tool based on Qt 5 and lm-sensors");
    m_enMap["Last15Seconds"] = QString::fromUtf8("Last 15 Seconds");
    m_enMap["Last30Seconds"] = QString::fromUtf8("Last 30 Seconds");
    m_enMap["Last45Seconds"] = QString::fromUtf8("Last 45 Seconds");
    m_enMap["Last1Minute"] = QString::fromUtf8("Last 1 Minute");
    m_enMap["Last5Minutes"] = QString::fromUtf8("Last 5 Minutes");
    m_enMap["Last10Minutes"] = QString::fromUtf8("Last 10 Minutes");
    m_enMap["Last30Minutes"] = QString::fromUtf8("Last 30 Minutes");
    m_enMap["Last1Hour"] = QString::fromUtf8("Last 1 Hour");
    m_enMap["Last6Hours"] = QString::fromUtf8("Last 6 Hours");
    m_enMap["Last12Hours"] = QString::fromUtf8("Last 12 Hours");
    m_enMap["Last24Hours"] = QString::fromUtf8("Last 24 Hours");
    m_enMap["Last48Hours"] = QString::fromUtf8("Last 48 Hours");
    m_enMap["Minutes"] = QString::fromUtf8("Minutes");
    m_enMap["Hours"] = QString::fromUtf8("Hours");
    m_enMap["Seconds"] = QString::fromUtf8("Seconds");
    m_enMap["SetTimeWindow"] = QString::fromUtf8("Set Time Window");
    m_enMap["DataWindowHint"] = QString::fromUtf8("Sets the data retention and statistics table window.");
    m_enMap["SelectedSensor"] = QString::fromUtf8("Selected Sensor");
    m_enMap["Browse"] = QString::fromUtf8("Browse...");
    m_enMap["OpenLogFolder"] = QString::fromUtf8("Open Log Folder");
    m_enMap["ShowMainWindow"] = QString::fromUtf8("Show Main Window");
    m_enMap["SensorInitFail"] = QString::fromUtf8("Sensor Initialization Failed");
    m_enMap["SensorInitFailText"] = QString::fromUtf8("Cannot initialize lm-sensors.\nPlease install lm-sensors and run sensors-detect.\nRunning in UI-only / simulation mode.");
    m_enMap["NoSensor"] = QString::fromUtf8("No available sensor");
    m_enMap["NoSensorDetected"] = QString::fromUtf8("No temperature sensor detected");
    m_enMap["History"] = QString::fromUtf8("History Points");
    m_enMap["BufferSize"] = QString::fromUtf8("Memory Buffer Size");
    m_enMap["Tray"] = QString::fromUtf8("Enable System Tray");
    m_enMap["StartMinimized"] = QString::fromUtf8("Start Minimized to Tray");
    m_enMap["Image"] = QString::fromUtf8("Image");
    m_enMap["Report"] = QString::fromUtf8("Report");
    m_enMap["CurrentView"] = QString::fromUtf8("Current Values View");
    m_enMap["ClearData"] = QString::fromUtf8("Clear Data");
    m_enMap["DataCleared"] = QString::fromUtf8("Data cleared, re-collecting...");
    m_enMap["AlarmOver"] = QString::fromUtf8("over threshold");
    m_enMap["StopMonitoring"] = QString::fromUtf8("Stop Monitoring");
    m_enMap["StartMonitoring"] = QString::fromUtf8("Start Monitoring");
    m_enMap["Version"] = QString::fromUtf8("Version");
    m_enMap["Author"] = QString::fromUtf8("Author");
    m_enMap["Build"] = QString::fromUtf8("Build");
    m_enMap["CurveSelected"] = QString::fromUtf8("Selected curve: %1");
    m_enMap["ChooseColorFor"] = QString::fromUtf8("Choose Color for %1");
    m_enMap["AboutTitle"] = QString::fromUtf8("About QtMonitor");
    m_enMap["AboutDescription"] = QString::fromUtf8("Real-time temperature monitoring tool based on Qt 5 and lm-sensors");
    m_enMap["AboutFeatures"] = QString::fromUtf8("Features: live plotting, data export, CSV logging, threshold alerts, system tray, remote sync");
    m_enMap["Close"] = QString::fromUtf8("Close");
    m_enMap["OK"] = QString::fromUtf8("OK");
    m_enMap["Cancel"] = QString::fromUtf8("Cancel");
    m_enMap["Format"] = QString::fromUtf8("Format");
    m_enMap["SavePath"] = QString::fromUtf8("Save Path");
    m_enMap["TimeRange"] = QString::fromUtf8("Time Range");
    m_enMap["AvailableRange"] = QString::fromUtf8("Available Range");
    m_enMap["IncludeStats"] = QString::fromUtf8("Include Statistics");
    m_enMap["SelectAll"] = QString::fromUtf8("Select All");
    m_enMap["SelectNone"] = QString::fromUtf8("Select None");
    m_enMap["Enabled"] = QString::fromUtf8("Enabled");
    m_enMap["EnableAlarms"] = QString::fromUtf8("Enable Alarms");
    m_enMap["Threshold"] = QString::fromUtf8("Threshold");
    m_enMap["SetAllTo"] = QString::fromUtf8("Set All To...");
    m_enMap["ResetAll"] = QString::fromUtf8("Reset All");
    m_enMap["ShowAllGroup"] = QString::fromUtf8("Show All Group");
    m_enMap["HideAllGroup"] = QString::fromUtf8("Hide All Group");
    m_enMap["AlarmLabel"] = QString::fromUtf8("ALARM");
    m_enMap["MillisecondUnit"] = QString::fromUtf8(" ms");
    m_enMap["SecondUnit"] = QString::fromUtf8(" s");
    m_enMap["MegaByteUnit"] = QString::fromUtf8(" MB");
    m_enMap["FormatCSV"] = QString::fromUtf8("CSV");
    m_enMap["FormatImage"] = QString::fromUtf8("Image");
    m_enMap["TestSend"] = QString::fromUtf8("Test Send");
    m_enMap["TestTriggered"] = QString::fromUtf8("Test request triggered...");
    m_enMap["TestSuccess"] = QString::fromUtf8("Test OK");
    m_enMap["TestFailed"] = QString::fromUtf8("Test failed: %1");
    m_enMap["From"] = QString::fromUtf8("From");
    m_enMap["To"] = QString::fromUtf8("To");
    m_enMap["Auto"] = QString::fromUtf8("Auto");
    m_enMap["English"] = QString::fromUtf8("English");
    m_enMap["Chinese"] = QString::fromUtf8("Chinese");
    m_enMap["Points"] = QString::fromUtf8(" pts");
}
