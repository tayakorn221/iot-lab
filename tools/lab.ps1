<#
lab.ps1 — คำสั่งรวมของ iot-lab บน Windows (PowerShell 5.1 ขึ้นไป)
ทุกคำสั่งรันจากที่ไหนก็ได้ สคริปต์หาโฟลเดอร์ repo เอง · วิธีใช้ทีละสถานการณ์อยู่ใน docs/RUNBOOK.md

  .\tools\lab.ps1                      รายการคำสั่ง
  .\tools\lab.ps1 up                   เปิด broker (Docker)
  .\tools\lab.ps1 ingest               เปิด ingest (ค้างหน้าต่างไว้ · Ctrl+C ปิด)
  .\tools\lab.ps1 dashboard [-Lan]     เปิด dashboard ที่พอร์ต 8081 (-Lan = ให้เครื่องอื่นในวงเดียวกันเปิดได้)
  .\tools\lab.ps1 status               สรุปสถานะ: broker · พอร์ต · บอร์ด · ข้อมูลล่าสุดของแต่ละโหนด
  .\tools\lab.ps1 report [-Last 24h]   % ข้อมูลครบ + ช่องว่าง (เกณฑ์ด่าน 1/2)
  .\tools\lab.ps1 mac                  อ่าน MAC ของบอร์ดที่เสียบอยู่
  .\tools\lab.ps1 flash [-Node node-01] แฟลช โดยเช็ก MAC ก่อน กันแฟลชผิดบอร์ด
  .\tools\lab.ps1 monitor              ดู serial ของบอร์ด (Ctrl+C ปิด)
  .\tools\lab.ps1 test                 รันเทสต์ทั้งหมดที่ไม่ต้องใช้บอร์ด
  .\tools\lab.ps1 down                 หยุด broker
#>
param(
  [Parameter(Position = 0)]
  [ValidateSet('help', 'up', 'down', 'ingest', 'dashboard', 'status', 'report', 'mac', 'flash', 'monitor', 'test')]
  [string]$Cmd = 'help',
  [ValidateSet('node-01', 'node-02')]
  [string]$Node = 'node-01',
  [int]$Port = 8081,
  [switch]$Lan,
  [string]$ComPort = 'COM5',
  [string]$Last = '24h'
)

$Repo = Split-Path $PSScriptRoot -Parent
$Fw = Join-Path $Repo 'firmware\01-sensor-node'
$Pio = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\pio.exe'

# MAC ของบอร์ดแต่ละตัว (docs/journal/01-first-line.md) — บอร์ด CP2102 ราคาถูกได้ COM เดียวกันทุกตัว แยกจากเลขพอร์ตไม่ได้
$Macs = @{ 'node-01' = 'd8:bf:c0:97:35:08'; 'node-02' = 'd8:bf:c0:9b:b0:e0' }

function Get-LabRoot {
  # checkout หลัก iot-lab\ · รันจาก worktree ใน _work\<ชื่อ>\ ก็ชี้กลับมาที่นี่
  if ((Split-Path $Repo -Leaf) -eq 'iot-lab') { return $Repo }
  $main = Join-Path $Repo '..\..\iot-lab'
  if (Test-Path (Join-Path $main 'platform\docker-compose.yml')) { return (Resolve-Path $main).Path }
  return $Repo
}

# broker ต้อง mount config จาก iot-lab\ เสมอ ถ้า mount จาก worktree แล้ว worktree ถูกลบ
# Docker จะสร้าง mosquitto.conf เป็นโฟลเดอร์เปล่าแทน broker ขึ้นไม่ได้ (เจอจริง 2026-12-02 · platform/README.md)
$Compose = Join-Path (Get-LabRoot) 'platform\docker-compose.yml'

function Get-LabDb {
  # ฐานจริงมีที่เดียว: iot-lab\platform\data\iotlab.sqlite · รันจาก worktree ใน _work\ ก็ยังชี้ฐานนี้
  if ($env:IOTLAB_DB) { return $env:IOTLAB_DB }
  $own = Join-Path $Repo 'platform\data\iotlab.sqlite'
  $main = Join-Path (Get-LabRoot) 'platform\data\iotlab.sqlite'
  if ($main -ne $own -and -not (Test-Path $main)) { return $own }
  return $main
}

function Write-Step([string]$text) { Write-Host "==> $text" -ForegroundColor Cyan }
function Write-Bad([string]$text) { Write-Host "!!  $text" -ForegroundColor Red }

function Test-Docker {
  docker info --format '{{.ServerVersion}}' *> $null
  if ($LASTEXITCODE -ne 0) {
    Write-Bad 'Docker ยังไม่เปิด — เปิด Docker Desktop จาก Start menu แล้วรอไอคอนวาฬนิ่งก่อน'
    Write-Bad 'ถ้าเปิดแล้วล้มด้วย ".sock ... cannot be accessed" ดูวิธีแก้ใน platform\README.md หัวข้อกับดัก'
    exit 1
  }
}

function Test-PortFree([int]$p) {
  return -not (Get-NetTCPConnection -LocalPort $p -State Listen -ErrorAction SilentlyContinue)
}

function Get-BoardMac {
  $out = & $Pio pkg exec -p tool-esptoolpy -- esptool.py --port $ComPort read_mac | Out-String
  $m = [regex]::Match($out, 'MAC:\s*([0-9a-f:]{17})')
  if (-not $m.Success) {
    Write-Bad "อ่าน MAC จาก $ComPort ไม่ได้ — บอร์ดเสียบอยู่ไหม · มีโปรแกรมอื่นเปิดพอร์ตค้าง (monitor) หรือเปล่า"
    exit 1
  }
  return $m.Groups[1].Value
}

switch ($Cmd) {
  'help' {
    Get-Content $PSCommandPath -Encoding UTF8 | Select-Object -Skip 1 -First 14
  }

  'up' {
    Test-Docker
    Write-Step "เปิด broker (config จาก $Compose)"
    docker compose -f $Compose up -d
    docker ps --filter name=iotlab-broker --format '{{.Names}}  {{.Status}}  {{.Ports}}'
  }

  'down' {
    Test-Docker
    Write-Step 'หยุด broker (ข้อมูลที่ broker พักไว้ยังอยู่ใน volume)'
    docker compose -f $Compose stop
  }

  'ingest' {
    $db = Get-LabDb
    if (Test-PortFree 1883) { Write-Bad 'ไม่มีอะไรฟังพอร์ต 1883 — รัน "lab.ps1 up" ก่อน'; exit 1 }
    $running = Get-CimInstance Win32_Process -Filter "Name like 'python%'" |
      Where-Object { $_.CommandLine -match 'ingest[\\/]+ingest\.py' }
    if ($running) {
      Write-Bad "มี ingest รันอยู่แล้ว (PID $($running.ProcessId -join ', ')) — สองตัวใช้ client id เดียวกันจะเตะกันหลุดไปมา"
      Write-Bad 'ปิดหน้าต่างนั้นก่อน (Ctrl+C) แล้วค่อยรันใหม่'
      exit 1
    }
    Write-Step "ingest -> $db  (Ctrl+C ปิด)"
    $env:DB_PATH = $db
    $env:PYTHONIOENCODING = 'utf-8'
    py (Join-Path $Repo 'platform\ingest\ingest.py')
  }

  'dashboard' {
    $db = Get-LabDb
    if (-not (Test-PortFree $Port)) { Write-Bad "พอร์ต $Port มีโปรแกรมใช้อยู่แล้ว — ใช้ -Port อื่น เช่น -Port 8082"; exit 1 }
    $bind = '127.0.0.1'
    if ($Lan) {
      $bind = '0.0.0.0'
      $ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object { $_.IPAddress -notmatch '^(127\.|169\.254\.)' -and $_.InterfaceAlias -notmatch 'vEthernet|WSL|Loopback' }
      Write-Step 'ให้เพื่อนในวง Wi-Fi เดียวกันเปิด:'
      foreach ($ip in $ips) { Write-Host "      http://$($ip.IPAddress):$Port   ($($ip.InterfaceAlias))" }
      Write-Host "    เพื่อนเปิดไม่ขึ้น = Windows Firewall บล็อก · วิธีเปิดพอร์ตอยู่ใน docs\RUNBOOK.md หัวข้อ แชร์ให้เพื่อนดู"
    }
    Write-Step "dashboard <- $db  (Ctrl+C ปิด)"
    $env:PYTHONIOENCODING = 'utf-8'
    py (Join-Path $Repo 'platform\dashboard\app.py') --db $db --host $bind --port $Port
  }

  'status' {
    Write-Step 'broker'
    docker ps --filter name=iotlab-broker --format '    {{.Names}}  {{.Status}}' 2>$null
    if ($LASTEXITCODE -ne 0) { Write-Bad '    Docker ไม่ตอบ (ยังไม่เปิด?)' }

    Write-Step 'พอร์ตที่มีคนฟัง'
    foreach ($p in 1883, 8080, 8081) {
      $c = Get-NetTCPConnection -LocalPort $p -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
      if ($c) { Write-Host "    $p  เปิด (PID $($c.OwningProcess))" } else { Write-Host "    $p  -" }
    }

    Write-Step 'โปรเซส ingest / dashboard'
    Get-CimInstance Win32_Process -Filter "Name like 'python%'" |
      Where-Object { $_.CommandLine -match '(ingest\.py|app\.py)' } |
      ForEach-Object { Write-Host "    PID $($_.ProcessId)  $($_.CommandLine)" }

    Write-Step 'บอร์ดที่เสียบ USB'
    Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match 'CP210|CH340|USB.*UART' } |
      ForEach-Object { Write-Host "    $($_.Name)" }

    Write-Step 'ข้อมูลล่าสุด'
    $env:PYTHONIOENCODING = 'utf-8'
    py (Join-Path $Repo 'tools\lab_status.py') --db (Get-LabDb)
  }

  'report' {
    $env:PYTHONIOENCODING = 'utf-8'
    py (Join-Path $Repo 'tools\completeness.py') --db (Get-LabDb) --last $Last --gaps
  }

  'mac' {
    Write-Step "MAC ของบอร์ดที่ $ComPort"
    $mac = Get-BoardMac
    $who = ($Macs.GetEnumerator() | Where-Object { $_.Value -eq $mac }).Key
    if ($who) { Write-Host "    $mac  = $who" } else { Write-Host "    $mac  = ไม่รู้จัก (บอร์ดใหม่? เพิ่มใน `$Macs ของ lab.ps1 กับ journal)" }
  }

  'flash' {
    if (-not (Test-Path (Join-Path $Fw 'include\secrets.h'))) {
      Write-Bad 'ไม่มี include\secrets.h ใน repo นี้ — แฟลชไปบอร์ดจะต่อ Wi-Fi ไม่ได้'
      Write-Bad "ก๊อปจาก checkout ที่มีอยู่ หรือทำใหม่ตาม firmware\01-sensor-node\README.md ข้อ 1"
      exit 1
    }
    Write-Step "เช็กว่าบอร์ดที่ $ComPort คือ $Node จริง"
    $mac = Get-BoardMac
    if ($mac -ne $Macs[$Node]) {
      Write-Bad "บอร์ดที่เสียบอยู่ MAC $mac ไม่ใช่ $Node ($($Macs[$Node])) — ไม่แฟลช"
      exit 1
    }
    Write-Host "    ตรง: $mac"
    Write-Step "build + แฟลช $Node (ปิด monitor ทุกหน้าต่างก่อน ไม่งั้นพอร์ตไม่ว่าง)"
    Push-Location $Fw
    try { & $Pio run -e $Node -t upload --upload-port $ComPort } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { Write-Bad 'แฟลชไม่ผ่าน — ค้างที่ Connecting... ให้กดปุ่ม BOOT ค้างจนเห็นเปอร์เซ็นต์'; exit 1 }
  }

  'monitor' {
    Write-Step "serial $ComPort 115200 (Ctrl+C ปิด)"
    Push-Location $Fw
    try { & $Pio device monitor -p $ComPort -b 115200 } finally { Pop-Location }
  }

  'test' {
    $env:PYTHONIOENCODING = 'utf-8'
    Write-Step 'pytest: ingest + tools'
    py -m pytest (Join-Path $Repo 'platform\ingest') (Join-Path $Repo 'tools') -q
    $py = $LASTEXITCODE
    Write-Step 'เทสต์เฟิร์มแวร์บนโน้ตบุ๊ก (pio test -e native · ต้องมี gcc ใน PATH)'
    Push-Location $Fw
    try { & $Pio test -e native } finally { Pop-Location }
    if ($py -ne 0 -or $LASTEXITCODE -ne 0) { Write-Bad 'มีเทสต์ไม่ผ่าน'; exit 1 }
  }
}
