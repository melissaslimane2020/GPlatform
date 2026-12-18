@echo off
rem GPlatform-generated Gradle Wrapper launcher. The official, checksum-pinned
rem Gradle Wrapper JAR is installed by the exporter; no global Gradle is used.
setlocal
set "APP_HOME=%~dp0"
if defined JAVA_HOME (
  set "JAVA_EXE=%JAVA_HOME%\bin\java.exe"
) else (
  set "JAVA_EXE=java.exe"
)
where "%JAVA_EXE%" >nul 2>nul
if errorlevel 1 (
  echo ERROR: JDK 17 is required. Set JAVA_HOME or put java.exe on PATH. 1>&2
  exit /b 1
)
set "WRAPPER_JAR=%APP_HOME%gradle\wrapper\gradle-wrapper.jar"
if not exist "%WRAPPER_JAR%" (
  echo ERROR: verified Gradle Wrapper JAR is missing. Regenerate this project with the GPlatform Android exporter. 1>&2
  exit /b 1
)
"%JAVA_EXE%" -classpath "%WRAPPER_JAR%" org.gradle.wrapper.GradleWrapperMain %*
exit /b %ERRORLEVEL%
