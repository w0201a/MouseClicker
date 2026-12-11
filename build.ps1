param([switch]$Test,[switch]$NoDeploy,[string]$Compiler = '',[string]$EmbeddedSettings = '')
$ErrorActionPreference = 'Stop'
if (!$Compiler) { $Compiler = $env:CC }
if (!$Compiler) {
    $taskCommand = Get-Command gcc.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($taskCommand) { $Compiler = $taskCommand.Source }
}
if (!$Compiler) {
    $taskCandidates = @(
        (Join-Path $PSScriptRoot '..\Tools\npp-build\mingw64\bin\gcc.exe'),
        'C:\msys64\ucrt64\bin\gcc.exe',
        'C:\msys64\mingw64\bin\gcc.exe'
    )
    $Compiler = $taskCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
if (!$Compiler) { throw '需要 Windows x64 MinGW-w64 GCC。将 gcc.exe 加入 PATH，或使用 -Compiler 指定路径。详见 docs/BUILDING.md。' }
$taskCompilerCommand = Get-Command $Compiler -CommandType Application -ErrorAction Stop | Select-Object -First 1
$compilerPath = $taskCompilerCommand.Source
$taskTarget = & $compilerPath '-dumpmachine'
if ($LASTEXITCODE -ne 0 -or $taskTarget -notmatch '^x86_64-.*mingw32$') { throw "需要 Windows x64 MinGW-w64 工具链，当前目标为：$taskTarget" }
$env:PATH = (Split-Path $compilerPath) + ';' + $env:PATH
foreach ($name in @('dist','artifacts')) { [IO.Directory]::CreateDirectory((Join-Path $PSScriptRoot $name)) | Out-Null }
$common = @('-std=c11','-Os','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-function','-finput-charset=UTF-8','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-ident','-ffunction-sections','-fdata-sections','-nostdlib','-municode','-Wl,--entry,entry','-Wl,--gc-sections','-Wl,--stack=131072','-Wl,--dynamicbase,--nxcompat','-Wl,--no-insert-timestamp','-s')
$resourceCompiler = Join-Path (Split-Path $compilerPath) 'windres.exe'
if (!(Test-Path -LiteralPath $resourceCompiler)) { throw "未找到资源编译器：$resourceCompiler" }
$resource = Join-Path $PSScriptRoot 'artifacts\resources.o'
$taskResourceSource = Join-Path $PSScriptRoot 'assets\app.rc'
if ($EmbeddedSettings) {
    $taskEmbeddedFile = Get-Item -LiteralPath $EmbeddedSettings -ErrorAction Stop
    if ($taskEmbeddedFile.PSIsContainer -or $taskEmbeddedFile.Length -lt 1 -or $taskEmbeddedFile.Length -gt 8191) { throw '内置初始配置必须是 1–8191 字节的文件。' }
    $taskEmbeddedResource = $taskEmbeddedFile.FullName.Replace('\','/')
    if ($taskEmbeddedResource.Contains('"')) { throw '内置配置路径不能包含引号。' }
    $taskResourceText = [IO.File]::ReadAllText($taskResourceSource) + "`r`n101 RCDATA `"$taskEmbeddedResource`"`r`n"
    $taskResourceSource = Join-Path $PSScriptRoot 'artifacts\embedded-resources.rc'
    [IO.File]::WriteAllText($taskResourceSource,$taskResourceText,[Text.UTF8Encoding]::new($false))
}
& $resourceCompiler '-I' (Join-Path $PSScriptRoot 'assets') '-i' $taskResourceSource '-o' $resource '-O' 'coff'
if ($LASTEXITCODE -ne 0) { throw '资源编译失败' }
$mapFile = '-Wl,-Map=' + (Join-Path $PSScriptRoot 'artifacts\MouseClicker.map')
& $compilerPath @common '-mwindows' (Join-Path $PSScriptRoot 'src\main.c') $resource $mapFile '-o' (Join-Path $PSScriptRoot 'artifacts\MouseClicker.exe') '-luser32' '-lgdi32' '-lkernel32' '-ladvapi32'
if ($LASTEXITCODE -ne 0) { throw '编译失败' }
if (!$NoDeploy) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'artifacts\MouseClicker.exe') -Destination (Join-Path $PSScriptRoot 'dist\鼠标连点器.exe') -Force }
Get-Item -LiteralPath (Join-Path $PSScriptRoot 'artifacts\MouseClicker.exe') | Select-Object FullName,Length
if ($Test) {
    & $compilerPath @common '-mconsole' (Join-Path $PSScriptRoot 'tests\core_tests.c') '-o' (Join-Path $PSScriptRoot 'artifacts\core_tests.exe') '-lkernel32'
    if ($LASTEXITCODE -ne 0) { throw '测试编译失败' }
    & (Join-Path $PSScriptRoot 'artifacts\core_tests.exe')
    if ($LASTEXITCODE -ne 0) { throw '核心测试失败' }
    & $compilerPath @common '-DCLICKER_QA' '-mwindows' (Join-Path $PSScriptRoot 'src\main.c') $resource '-o' (Join-Path $PSScriptRoot 'artifacts\MouseClickerQA.exe') '-luser32' '-lgdi32' '-lkernel32' '-ladvapi32'
    if ($LASTEXITCODE -ne 0) { throw '诊断构建失败' }
}
