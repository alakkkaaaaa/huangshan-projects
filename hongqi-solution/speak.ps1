param([Parameter(Mandatory)][string]$OutputPath)

$ErrorActionPreference = 'Stop'
$speech = $null
try {
    Add-Type -AssemblyName System.Speech
    [Console]::InputEncoding = [Text.UTF8Encoding]::new($false)
    $phrase = [Console]::In.ReadToEnd()
    $speech = [System.Speech.Synthesis.SpeechSynthesizer]::new()
    $voices = $speech.GetInstalledVoices() | Where-Object {
        $_.Enabled -and $_.VoiceInfo.Gender -eq 'Female' -and $_.VoiceInfo.Culture.Name -in @('zh-CN','zh-TW')
    }
    $voice = $voices | Sort-Object { $_.VoiceInfo.Culture.Name -ne 'zh-CN' } | Select-Object -First 1
    if (!$voice) { throw 'No installed Mandarin female voice. Add Chinese speech in Windows settings.' }
    $speech.SelectVoice($voice.VoiceInfo.Name)
    $format = [System.Speech.AudioFormat.SpeechAudioFormatInfo]::new(16000, 'Sixteen', 'Mono')
    $speech.SetOutputToWaveFile($OutputPath, $format)
    $lang = $voice.VoiceInfo.Culture.Name
    $escaped = [Security.SecurityElement]::Escape($phrase)
    $speech.SpeakSsml(@"
<speak version="1.0" xmlns="http://www.w3.org/2001/10/synthesis" xml:lang="$lang">
  <prosody rate="+12%" pitch="+8%">$escaped</prosody>
</speak>
"@)
} finally {
    if ($speech) { $speech.Dispose() }
}
