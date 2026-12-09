# Keep the Jupiter AppId and AppUserModelId for in-place upgrades and existing pins.
$App = @{
    AppName        = 'Universal Video Downloader'
    AppExe         = 'UniversalVideoDownloader.exe'
    AppId          = '4279609E-54CC-41BA-B235-B8283DDBFF7E'
    AppUserModelId = 'Jupiter.UniversalVideoDownloader'
}

# The titania-ui checkout this build used: a FETCHCONTENT_SOURCE_DIR override or the pinned copy.
function Get-TitaniaUiRoot([string] $BuildDir) {
    $cache = Join-Path $BuildDir 'CMakeCache.txt'
    if (!(Test-Path -LiteralPath $cache)) { throw "Configure and build $BuildDir first." }
    $override = Select-String -LiteralPath $cache -Pattern '^FETCHCONTENT_SOURCE_DIR_TITANIA_UI:\w+=(.+)$' | Select-Object -First 1
    if ($override) { return $override.Matches[0].Groups[1].Value }
    return Join-Path $BuildDir '_deps\titania_ui-src'
}
