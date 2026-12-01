Option Explicit
Const RutaDesdeInicio = ""
Dim fs, sh, env, root, startup, pointer, opt, arch, name, dest, fd, body, rel, marker
Set fs = CreateObject("Scripting.FileSystemObject")
Set sh = CreateObject("WScript.Shell")
Set env = sh.Environment("Process")
root = fs.GetParentFolderName(WScript.ScriptFullName)
startup = sh.SpecialFolders("Startup")
dest = fs.BuildPath(startup, "BrilloMonitorHotkeys.vbs")
pointer = fs.BuildPath(sh.ExpandEnvironmentStrings("%USERPROFILE%"), ".BrilloMonitor-inicio.txt")
opt = ""
If WScript.Arguments.Count > 0 Then opt = LCase(WScript.Arguments(0))
If opt = "/instalar" Then
    rel = RelativeFolder(startup, root)
    Set fd = fs.OpenTextFile(WScript.ScriptFullName, 1)
    body = fd.ReadAll
    fd.Close
    marker = "Const RutaDesdeInicio = " & Chr(34) & Chr(34)
    body = Replace(body, marker, "Const RutaDesdeInicio = " & Chr(34) & rel & Chr(34), 1, 1)
    If rel = "" Then
        ' Different volumes have no common relative path. Keep the location in user data.
        Set fd = fs.CreateTextFile(pointer, True, True)
        fd.WriteLine root
        fd.Close
    ElseIf fs.FileExists(pointer) Then
        fs.DeleteFile pointer, True
    End If
    Set fd = fs.CreateTextFile(dest, True, True)
    fd.Write body
    fd.Close
    WScript.Quit 0
End If
If opt = "/quitar" Then
    If fs.FileExists(dest) Then fs.DeleteFile dest, True
    If fs.FileExists(pointer) Then fs.DeleteFile pointer, True
    WScript.Quit 0
End If
If StrComp(root, startup, vbTextCompare) = 0 Then
    If RutaDesdeInicio <> "" Then
        root = fs.GetAbsolutePathName(fs.BuildPath(root, RutaDesdeInicio))
    Else
        If Not fs.FileExists(pointer) Then WScript.Quit 2
        Set fd = fs.OpenTextFile(pointer, 1, False, -1)
        root = fd.ReadLine
        fd.Close
    End If
End If
arch = UCase(env("PROCESSOR_ARCHITEW6432"))
If arch = "" Then arch = UCase(env("PROCESSOR_ARCHITECTURE"))
Select Case arch
    Case "AMD64": name = "BrilloMonitorHotkeys.exe"
    Case "ARM64": name = "BrilloMonitorHotkeys_arm64.exe"
    Case "X86":   name = "BrilloMonitorHotkeys_x86.exe"
    Case Else: WScript.Quit 2
End Select
Dim exe
exe = fs.BuildPath(root, name)
If Not fs.FileExists(exe) Then WScript.Quit 2
sh.Run Chr(34) & exe & Chr(34), 0, False

Function RelativeFolder(origin, target)
    Dim a, b, i, j, result
    RelativeFolder = ""
    If StrComp(fs.GetDriveName(origin), fs.GetDriveName(target), vbTextCompare) <> 0 Then Exit Function
    a = Split(origin, "\")
    b = Split(target, "\")
    i = 0
    Do While i <= UBound(a) And i <= UBound(b)
        If StrComp(a(i), b(i), vbTextCompare) <> 0 Then Exit Do
        i = i + 1
    Loop
    result = ""
    For j = i To UBound(a)
        If a(j) <> "" Then result = result & "..\"
    Next
    For j = i To UBound(b)
        If b(j) <> "" Then result = result & b(j) & "\"
    Next
    If result = "" Then result = ".\"
    RelativeFolder = Left(result, Len(result) - 1)
End Function
