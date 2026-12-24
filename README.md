# FET76 (VST3, Windows x64)

## Сборка на своём ПК
1. Установить Visual Studio 2022 Community (пункт «Разработка классических приложений на C++»), CMake и Git.
2. В папке проекта:
       cmake -B build -A x64
       cmake --build build --config Release
3. Скопировать build\FET76_artefacts\Release\VST3\FET76.vst3 в C:\Program Files\Common Files\VST3
4. Пересканировать плагины в DAW.

## Сборка без установки программ (GitHub)
Залить содержимое папки (включая скрытую .github) в репозиторий, открыть Actions,
дождаться build и скачать артефакт FET76-VST3.
