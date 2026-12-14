# ============================================================================
#  ui_dump.ps1 - dump the UI Automation tree of a process's top-level windows
#  usage: pwsh -File ui_dump.ps1 -ProcessId 1234 [-MaxDepth 12]
#  Output: one line per element: TYPE | name | x,y,w,h | enabled | offscreen
#  ASCII only (Windows PowerShell parses .ps1 as ANSI).
# ============================================================================
param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [int]$MaxDepth = 12
)

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes

$root = [System.Windows.Automation.AutomationElement]::RootElement
$cond = New-Object System.Windows.Automation.PropertyCondition(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $ProcessId)
$windows = $root.FindAll([System.Windows.Automation.TreeScope]::Children, $cond)

if ($windows.Count -eq 0) {
    Write-Output "NO_WINDOW"
    exit 1
}

function Dump-Element($el, $depth) {
    if ($depth -gt $MaxDepth) { return }
    $pad = ' ' * ($depth * 2)
    $type = $el.Current.ControlType.ProgrammaticName -replace 'ControlType\.', ''
    $name = $el.Current.Name
    $rect = $el.Current.BoundingRectangle
    $enabled = $el.Current.IsEnabled
    $offscreen = $el.Current.IsOffscreen
    $line = "{0}{1} | {2} | {3},{4},{5},{6} | enabled={7} offscreen={8}" -f `
        $pad, $type, $name, [int]$rect.X, [int]$rect.Y, [int]$rect.Width, [int]$rect.Height, $enabled, $offscreen
    Write-Output $line

    $walker = [System.Windows.Automation.TreeWalker]::RawViewWalker
    $child = $walker.GetFirstChild($el)
    while ($child -ne $null) {
        Dump-Element $child ($depth + 1)
        $child = $walker.GetNextSibling($child)
    }
}

foreach ($w in $windows) {
    Write-Output ("=== WINDOW: {0} ===" -f $w.Current.Name)
    Dump-Element $w 0
}
