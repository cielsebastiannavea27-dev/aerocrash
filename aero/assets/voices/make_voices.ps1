# Makes the crew voice clips once with Piper, a free neural voice engine (not Windows TTS).
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$tools = "$here\tools"
New-Item -ItemType Directory -Force $tools | Out-Null
$ProgressPreference = "SilentlyContinue"
if (-not (Test-Path "$tools\piper\piper.exe")) {
  Invoke-WebRequest https://github.com/rhasspy/piper/releases/download/2023.11.14-2/piper_windows_amd64.zip -OutFile "$tools\piper.zip"
  Expand-Archive "$tools\piper.zip" $tools -Force
}
$model = "$tools\voice.onnx"
$url = "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/libritts_r/medium/en_US-libritts_r-medium.onnx"
if (-not (Test-Path $model)) { Invoke-WebRequest $url -OutFile $model; Invoke-WebRequest "$url.json" -OutFile "$model.json" }
# change these two numbers to try other voices (0 to 900)
$captain = 92; $officer = 14
foreach ($line in Get-Content "$here\lines.txt") {
  $id, $event, $side, $mood, $text = $line.Split("|")
  $speaker = if ($side -eq "0") { $captain } else { $officer }
  $speed, $vary, $rhythm = switch ($mood) { "calm" { "1.08","0.55","0.7" } "worried" { "0.95","0.8","0.95" } default { "0.78","0.95","1.1" } }
  $text | & "$tools\piper\piper.exe" --model $model --speaker $speaker --length_scale $speed --noise_scale $vary --noise_w $rhythm --output_file "$here\$id.wav"
  Write-Host "$id  $text"
}
Write-Host "Voices ready."
