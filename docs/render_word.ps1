param([string]$InputDocx,[string]$OutputPdf)
$ErrorActionPreference='Stop'
$wordApp=$null
$wordDocument=$null
function Invoke-WordCall([scriptblock]$Operation) {
    for($attempt=0;$attempt -lt 20;$attempt++) {
        try { return (& $Operation) } catch {
            if($_.Exception.Message -notmatch '0x80010001|0x8001010A|rejected|拒绝|繁忙') { throw }
            if($attempt -eq 19) { throw }
            Start-Sleep -Milliseconds 500
        }
    }
}
try {
    $wordApp=New-Object -ComObject Word.Application
    Invoke-WordCall { $wordApp.Visible=$false }
    Invoke-WordCall { $wordApp.DisplayAlerts=0 }
    $wordDocument=Invoke-WordCall { $wordApp.Documents.Open($InputDocx,$false,$true) }
    Invoke-WordCall { $wordDocument.Repaginate() }
    Invoke-WordCall { $wordDocument.ExportAsFixedFormat($OutputPdf,17) }
    Write-Output ('Rendered pages: '+(Invoke-WordCall { $wordDocument.ComputeStatistics(2) }))
} finally {
    if($wordDocument) { try { Invoke-WordCall { $wordDocument.Close(0) } } catch { Write-Warning $_ }; [void][Runtime.InteropServices.Marshal]::ReleaseComObject($wordDocument) }
    if($wordApp) { try { Invoke-WordCall { $wordApp.Quit() } } catch { Write-Warning $_ }; [void][Runtime.InteropServices.Marshal]::ReleaseComObject($wordApp) }
}
