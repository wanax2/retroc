@echo off
rem Build WWIV 4.1x/4.2x with RetroC 5.0: large model, Turbo C++ 1.0 rules.
rem Set RCC to where RetroC is installed.
if "%RCC%"=="" set RCC=F:\RetroC\bin\rcc.exe

%RCC% -ml -Vtcpp1 -w- -eBBS.EXE BBS.C BBSUTL.C BBSUTL1.C COM.C CONIO.C CONNECT1.C EXTRN.C MSGBASE.C MSGBASE1.C SHRINK.C SR.C UTILITY.C ^
  XFER.C NETSUP.C NEWUSER.C SYSOPF.C VOTEEDIT.C GFLEDIT.C TEDIT.C CHNEDIT.C UEDIT.C DIREDIT.C SUBEDIT.C XFEROVL.C ^
  MULTMAIL.C GFILES.C DEFAULTS.C MISCCMD.C XINIT.C XFERTMP.C BATCH.C SRRCV.C SRSEND.C
if errorlevel 1 goto end
%RCC% -ml -Vtcpp1 -w- -eRETURN.EXE RETURN.C
if errorlevel 1 goto end
if exist LOADER.ASM %RCC% -eBBS.COM LOADER.ASM
:end
