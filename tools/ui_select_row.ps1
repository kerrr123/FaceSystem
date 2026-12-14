# ============================================================================
#  ui_select_row.ps1 - select a table row/cell by its UIA Name property
#
#  Qt exposes every QTableWidget cell as a DataItem whose Name is the cell text,
#  so "select the row whose first cell is 1002" means: find the DataItem named
#  "1002" and fire SelectionItemPattern.Select() on it. That is exactly what a
#  mouse click on the row does, and it is reliable regardless of display scaling.
#
#  ASCII only on purpose: Windows PowerShell parses .ps1 as ANSI.
# ============================================================================
param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$ControlType = 'DataItem',
    [int]$Index = 0
)

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes

$root = [System.Windows.Automation.AutomationElement]::RootElement
$winCond = New-Object System.Windows.Automation.PropertyCondition(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $ProcessId)
$windows = $root.FindAll([System.Windows.Automation.TreeScope]::Children, $winCond)
if ($windows.Count -eq 0) {
    Write-Output "NO_WINDOW"
    exit 1
}

$hits = New-Object 'System.Collections.Generic.List[object]'
foreach ($w in $windows) {
    $found = $w.FindAll([System.Windows.Automation.TreeScope]::Descendants,
        [System.Windows.Automation.Condition]::TrueCondition)
    foreach ($e in $found) {
        $t = $e.Current.ControlType.ProgrammaticName -replace 'ControlType\.', ''
        if ($t -ne $ControlType) { continue }
        if ($e.Current.Name -ne $Name) { continue }
        $hits.Add($e)
    }
}

if ($hits.Count -le $Index) {
    Write-Output ("NOT_FOUND:{0} (matched {1})" -f $Name, $hits.Count)
    exit 2
}

$node = $hits[$Index]
try {
    $pat = $node.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
    $pat.Select()
    Write-Output ("SELECTED:{0}|id={1}" -f $Name, $node.Current.AutomationId)
} catch {
    Write-Output ("NO_PATTERN:{0}|{1}" -f $Name, $_.Exception.Message)
    exit 3
}
