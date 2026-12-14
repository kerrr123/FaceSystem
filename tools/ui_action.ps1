# ============================================================================
#  ui_action.ps1 - drive the Qt GUI through UI Automation
#
#  Two ways to locate a widget:
#    1) -Target <key>   : semantic key mapped to the widget's display text
#                         (buttons / radio buttons / tab items expose their text
#                          as the UIA Name property).
#    2) -IdSuffix <str> : match the UIA AutomationId, which Qt fills with the
#                         widget object path, e.g.
#                         "QApplication.MainWindow.headerBar.logoutBtn".
#
#  actions: invoke | select | settext | read | rect | clickat | names | hasname
#           | windowtitles
#
#  ASCII only body: Windows PowerShell parses .ps1 as ANSI, so Chinese text must
#  stay inside the mapping table below together with a UTF-8 BOM on this file.
# ============================================================================
param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [string]$Target = '',
    [string]$Action = 'invoke',
    [string]$Text = '',
    [string]$Filter = '',
    [string]$IdSuffix = '',
    [int]$Index = 0,
    [int]$X = 0,
    [int]$Y = 0
)

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class MouseApi {
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extra);
    public static void Click(int x, int y) {
        SetCursorPos(x, y);
        System.Threading.Thread.Sleep(120);
        mouse_event(0x0002, 0, 0, 0, UIntPtr.Zero);
        System.Threading.Thread.Sleep(60);
        mouse_event(0x0004, 0, 0, 0, UIntPtr.Zero);
    }
}
"@

# ---- key -> @(controlType, displayName, ordinal) ---------------------------------
$map = @{
    'loginButton'    = @('Button', '登 录', 0)
    'userEdit'       = @('Edit', '', 0)
    'pwdEdit'        = @('Edit', '', 1)
    'adminRadio'     = @('RadioButton', '管理员', 0)
    'staffRadio'     = @('RadioButton', '普通用户', 0)
    'logoutBtn'      = @('Button', '退出登录', 0)
    'dbLoginBtn'     = @('Button', '数据库连接', 0)
    'startBtn'       = @('Button', '开启考勤', 0)
    'stopBtn'        = @('Button', '停止', 0)
    'captureBtn'     = @('Button', '采集人脸(10张)', 0)
    'importBtn'      = @('Button', '导入照片', 0)
    'deleteBtn'      = @('Button', '删除选中员工', 0)
    'refreshBtn'     = @('Button', '刷新列表', 0)
    'demoBtn'        = @('Button', '生成演示数据', 0)
    'clearAllBtn'    = @('Button', '清空业务数据', 0)
    'clearDemoBtn'   = @('Button', '清空演示数据', 0)
    'setPwdDefaultBtn' = @('Button', '修改默认密码', 0)
    'setWorkTimeBtn' = @('Button', '修改上班时间', 0)
    'inputEdit'      = @('Edit', '', 0)
    'queryBtn'       = @('Button', '查询', 0)
    'statBtn'        = @('Button', '查询', 0)
    'exportBtn'      = @('Button', '导出 Excel', 0)
    'exportMyBtn'    = @('Button', '导出我的考勤', 0)
    'exportStatBtn'  = @('Button', '导出统计报表', 0)
    'changePwdBtn'   = @('Button', '确认修改', 0)
    'allRadio'       = @('RadioButton', '全部记录', 0)
    'dayRadio'       = @('RadioButton', '按日期查询', 0)
    'tabAttendance'  = @('TabItem', '考勤打卡', 0)
    'tabEmployee'    = @('TabItem', '员工管理', 0)
    'tabRecord'      = @('TabItem', '考勤记录', 0)
    'tabMyRecord'    = @('TabItem', '我的考勤记录', 0)
    'tabStat'        = @('TabItem', '考勤统计', 0)
    'tabPassword'    = @('TabItem', '修改密码', 0)
    'tabLeaveApply'  = @('TabItem', '请假申请', 0)
    'tabLeaveReview' = @('TabItem', '请假审批', 0)
    'tabAdminAccount'= @('TabItem', '注册管理员账户', 0)
    'empNoEdit'      = @('Edit', '', 0)
    'nameEdit'       = @('Edit', '', 1)
    'deptEdit'       = @('Edit', '', 2)
    'initPwdEdit'    = @('Edit', '', 3)
    'pwdOldEdit'     = @('Edit', '', 0)
    'pwdNewEdit'     = @('Edit', '', 1)
    'pwdConfirmEdit' = @('Edit', '', 2)
    'oldPwdEdit'     = @('Edit', '', 0)
    'newPwdEdit'     = @('Edit', '', 1)
    'confirmPwdEdit' = @('Edit', '', 2)
    'msgOk'          = @('Button', '确定', 0)
    'msgYes'         = @('Button', '是', 0)
    'msgNo'          = @('Button', '否', 0)
    # QMessageBox built-in buttons keep their English text because this build
    # loads no Qt translation, so both spellings must stay reachable.
    'msgYesEn'       = @('Button', 'Yes', 0)
    'msgNoEn'        = @('Button', 'No', 0)
    'msgOkEn'        = @('Button', 'OK', 0)
    'dlgOk'          = @('Button', 'OK', 0)
    'dlgCancel'      = @('Button', 'Cancel', 0)
    'fileSave'       = @('Button', '保存(S)', 0)
    'fileNameEdit'   = @('Edit', '', 0)
    'qtSave'         = @('Button', 'Save', 0)
    'qtCancel'       = @('Button', 'Cancel', 0)
}

$root = [System.Windows.Automation.AutomationElement]::RootElement
$winCond = New-Object System.Windows.Automation.PropertyCondition(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $ProcessId)
$windows = $root.FindAll([System.Windows.Automation.TreeScope]::Children, $winCond)

if ($windows.Count -eq 0) {
    Write-Output "NO_WINDOW"
    exit 1
}

function Get-AllElements {
    $list = New-Object 'System.Collections.Generic.List[object]'
    foreach ($w in $windows) {
        $found = $w.FindAll([System.Windows.Automation.TreeScope]::Descendants,
            [System.Windows.Automation.Condition]::TrueCondition)
        foreach ($e in $found) { $list.Add($e) }
    }
    return $list
}

if ($Action -eq 'typeat') {
    [MouseApi]::Click($X, $Y)
    Start-Sleep -Milliseconds 300
    [System.Windows.Forms.SendKeys]::SendWait($Text)
    Write-Output ("TYPED:{0}" -f $Text)
    exit 0
}
# ---- fire a left click at absolute screen coordinates ---------------------------
if ($Action -eq 'clickat') {
    [MouseApi]::Click($X, $Y)
    Write-Output ("CLICKED:{0},{1}" -f $X, $Y)
    exit 0
}

# ---- list controlType / automationId / name ------------------------------------
if ($Action -eq 'names') {
    foreach ($e in (Get-AllElements)) {
        $t = $e.Current.ControlType.ProgrammaticName -replace 'ControlType\.', ''
        if ($Filter -eq '' -or $t -eq $Filter) {
            Write-Output ("{0}`t{1}`t{2}" -f $t, $e.Current.AutomationId, $e.Current.Name)
        }
    }
    exit 0
}

# ---- exit 0 when some element name contains -Text -------------------------------
if ($Action -eq 'hasname') {
    foreach ($e in (Get-AllElements)) {
        if ($e.Current.Name -like ('*' + $Text + '*')) {
            Write-Output ("FOUND:{0}" -f $e.Current.Name)
            exit 0
        }
    }
    Write-Output "NOTFOUND"
    exit 3
}

# ---- list top level window titles ----------------------------------------------
if ($Action -eq 'windowtitles') {
    foreach ($w in $windows) { Write-Output $w.Current.Name }
    exit 0
}

$node = $null

# ---- locate by AutomationId suffix ---------------------------------------------
if ($IdSuffix -ne '') {
    $hits = New-Object 'System.Collections.Generic.List[object]'
    foreach ($e in (Get-AllElements)) {
        $aid = $e.Current.AutomationId
        if ($aid -ne '' -and ($aid -eq $IdSuffix -or $aid.EndsWith('.' + $IdSuffix) -or $aid.EndsWith($IdSuffix))) {
            $hits.Add($e)
        }
    }
    if ($hits.Count -le $Index) {
        Write-Output ("NOT_FOUND_ID:{0} (matched {1})" -f $IdSuffix, $hits.Count)
        exit 2
    }
    $node = $hits[$Index]
    $Target = $IdSuffix
}

if ($node -eq $null) {
    if ($Target -eq '' -or -not $map.ContainsKey($Target)) {
        Write-Output "BAD_TARGET:$Target"
        exit 1
    }
    $spec = $map[$Target]
    $wantType = $spec[0]
    $wantName = $spec[1]
    $wantOrdinal = $spec[2]
    if ($Index -gt 0) { $wantOrdinal = $Index }

    $candidates = New-Object 'System.Collections.Generic.List[object]'
    foreach ($e in (Get-AllElements)) {
        $t = $e.Current.ControlType.ProgrammaticName -replace 'ControlType\.', ''
        if ($wantType -ne '' -and $wantType -ne 'None' -and $t -ne $wantType) { continue }
        if ($wantName -ne '' -and $e.Current.Name -ne $wantName) { continue }
        $candidates.Add($e)
    }

    if ($candidates.Count -le $wantOrdinal) {
        Write-Output ("NOT_FOUND:{0} (matched {1})" -f $Target, $candidates.Count)
        exit 2
    }
    $node = $candidates[$wantOrdinal]
}

switch ($Action) {
    'invoke' {
        $pat = $node.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
        $pat.Invoke()
        Write-Output ("INVOKED:{0}" -f $Target)
    }
    'select' {
        $pat = $node.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
        $pat.Select()
        Write-Output ("SELECTED:{0}" -f $Target)
    }
    'settext' {
        $pat = $node.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern)
        $pat.SetValue($Text)
        Write-Output ("SET:{0}={1}" -f $Target, $Text)
    }
    'read' {
        $value = '(none)'
        try {
            $pat = $node.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern)
            $value = $pat.Current.Value
        } catch { }
        Write-Output ("READ:{0}|name={1}|value={2}|enabled={3}" -f $Target, $node.Current.Name, $value, $node.Current.IsEnabled)
    }
    'focus' {
        $node.SetFocus()
        Write-Output ("FOCUSED:{0}" -f $Target)
    }
    'sendkeys' {
        $node.SetFocus()
        Start-Sleep -Milliseconds 250
        [System.Windows.Forms.SendKeys]::SendWait($Text)
        Write-Output ("SENT:{0}" -f $Text)
    }
    'rect' {
        $r = $node.Current.BoundingRectangle
        Write-Output ("RECT:{0}|{1},{2},{3},{4}" -f $Target, [int]$r.X, [int]$r.Y, [int]$r.Width, [int]$r.Height)
    }
    default {
        Write-Output ("INFO:{0}|type={1}|name={2}|id={3}" -f $Target, $node.Current.ControlType.ProgrammaticName, $node.Current.Name, $node.Current.AutomationId)
    }
}
