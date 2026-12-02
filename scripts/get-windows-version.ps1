param(
    [DateTimeOffset]$Timestamp = [DateTimeOffset]::UtcNow,
    [ValidateRange(0, 65535)]
    [int]$BuildNumber = 0
)
$ErrorActionPreference = 'Stop'
# Windows maps the IANA Asia/Taipei zone to Taipei Standard Time.
$TaipeiTime = [TimeZoneInfo]::ConvertTimeBySystemTimeZoneId($Timestamp, 'Taipei Standard Time')
$Date = $TaipeiTime.ToString('yyyy.MM.dd', [Globalization.CultureInfo]::InvariantCulture)
Write-Output "$Date.$BuildNumber"
