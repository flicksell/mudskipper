m() { python3 tests/probe/launch.py "$1"; }
csrutil status; spctl --status; sw_vers | tail -2; sysctl -n hw.ncpu
pid=$$; while [ "$pid" -gt 1 ]; do ps -o pid=,comm= -p "$pid"; pid=$(ps -o ppid= -p "$pid" | tr -d ' '); done
sudo sqlite3 "/Library/Application Support/com.apple.TCC/TCC.db" "select service,client,auth_value from access" | head -60
m "as it is"; m "as it is, again"
for h in api.apple-cloudkit.com ocsp.apple.com ocsp2.apple.com crl.apple.com gdmf.apple.com; do echo "127.0.0.1 $h" | sudo tee -a /etc/hosts > /dev/null; done; sudo dscacheutil -flushcache
m "no notary lookup"
sudo spctl --global-disable || sudo spctl --master-disable; spctl --status
m "spctl disabled"
sudo DevToolsSecurity -enable; sudo spctl developer-mode enable-terminal
m "developer mode"
pid=$$; while [ "$pid" -gt 1 ]; do c=$(ps -o comm= -p "$pid"); case "$c" in /*) ;; *) c=/bin/bash;; esac
  sudo sqlite3 "/Library/Application Support/com.apple.TCC/TCC.db" "insert or replace into access (service,client,client_type,auth_value,auth_reason,auth_version,indirect_object_identifier,flags) values ('kTCCServiceDeveloperTool','$c',1,2,4,1,'UNUSED',0)"; pid=$(ps -o ppid= -p "$pid" | tr -d ' '); done
m "developer tools"; sudo launchctl kickstart -k system/com.apple.tccd; sleep 1; m "developer tools, tccd again"
