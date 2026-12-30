#!/bin/bash
# armhf builds of the reconstructed Settings app and pages, with NON_MATCHING on.
S=~/MeeGo/g81-rebuilt/src; L=~/MeeGo/g81-rebuilt/log; mkdir -p $L
export DCPSRC=$S/duicontrolpanel-pr13
TCB=$HOME/QtSDK/Madde/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-
make -C $S/settings-applets-match originals > $L/originals.log 2>&1 || echo originals failed
one() { r=$1 t=$2
  if [ $r = settings-applets-match ]; then
    { make -C $S/$r T=$t target && make -C $S/$r T=$t CXX="${TCB}g++ -DNON_MATCHING" lib; } > $L/$t.log 2>&1
  else make -C $S/$r/match CXX="${TCB}g++ -DNON_MATCHING" all-targets > $L/$r.log 2>&1; fi && echo "ok $r $t" || echo "FAIL $r $t"; }
export -f one; export S L TCB
{ for r in duicontrolpanel-pr13 controlpanelapplets-pr13 im-settings-applet-pr13 meegotouch-systemui-pr13; do echo $r all; done
  for t in datetime displaylanguage regionformat storage devmode network sim counters datacounterdialog eventfeedupdate mynokia call datepicker2 timepicker internet bluetooth nfc conbtdui coninetdui conndui certificates connfcdui conwlandui location locksettings; do echo settings-applets-match $t; done
} | xargs -P6 -L1 bash -c "one \$0 \$1"
echo finished
