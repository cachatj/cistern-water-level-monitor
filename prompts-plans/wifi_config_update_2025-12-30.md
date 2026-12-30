What Was Applied & Verified
• Wi-Fi & HTTP reliability (C++ src/main.cpp, c++ src/admin_web.cpp):
• Switched from WIFI_AP_STA → WIFI_STA at full 19.5 dBm TX power (RSSI improved from -79 dBm →
-73 dBm ).
• Clamped Wi-Fi interface MTU to 640 (576 -byte checked streaming chunks for / and / data. csv),
bypassing both the cross-subnet MTU drop and the Arduino WebServer silent-drop bug on weak Wi-Fi.
• Verified 3/3 consecutive admin page loads (20,769 bytes): 0.45 s, 0.54 s, 2.42 s .
• Clean CSV for Test Week 2 (C++ src/admin_web.cpp):
• Added POST /api/history/clear and ran it → {"cleared": true, "rows":0} .
• Confirmed / data. csv now contains only the 16-column header row (ø data rows), and cleared the e-
paper trend chart so Test Week 2 starts completely fresh. (Your Test Week 1 snapshot remains backed up at
• cistern_history_backup.csv.)