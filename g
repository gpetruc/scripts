#!/bin/bash
SAVCOL=${CMSSW_PS1_COLOR}
export SCRAM_ARCH=$(pwd | perl -ne 'chomp; $a=$ENV{"SCRAM_ARCH"}; if (s{(CMSSW_\d_\d[0-9A-Za-z_\-]+)/src.*}{$1}) { chdir("$_/.SCRAM"); @a = glob("slc*"); if (@a) { $a = shift(@a); } }; print $a ');

if test -f $PWD/env.sh; then
    export src=$PWD
    source $PWD/env.sh;
    . ~/sh/d; 
    . ~/sh/vg
    return; 
fi;

if which scramv1 > /dev/null 2>&1; then : ; else
  source /cvmfs/grid.cern.ch/etc/profile.d/setup-cvmfs-ui.sh
  source /cvmfs/cms.cern.ch/cmsset_default.sh
  export CMS_PATH=/cvmfs/cms-ib.cern.ch/week0
fi;

## BUGFIX
if [[ "$LD_LIBRARY_PATH" == "" ]] ; then 
    CMSSW_BASE_VERSION=${CMSSW_VERSION%_patch*}
    if [[ "$CMSSW_BASE_VERSION" != "$CMSSW_VERSION" ]]; then # patch release
        export LD_LIBRARY_PATH=/cvmfs/cms.cern.ch/${SCRAM_ARCH}/cms/cmssw-patch/${CMSSW_VERSION}/external/${SCRAM_ARCH}/lib ; 
    else
        export LD_LIBRARY_PATH=/cvmfs/cms.cern.ch/${SCRAM_ARCH}/cms/cmssw/${CMSSW_VERSION}/external/${SCRAM_ARCH}/lib ; 
    fi;
    if [ \! -d $LD_LIBRARY_PATH ] ; then ## brute-force solution
         for D in $(echo $PATH | sed 's/:/\n/g' | grep CMSSW | grep cvmfs | sed 's#/bin#/lib#' ); do 
            test -d $D && export LD_LIBRARY_PATH=$LD_LIBRARY_PATH:$D
         done;
    fi;
fi
eval $(scramv1 runtime -sh);
if [[ "${SAVCOL}" != "" ]]; then export CMSSW_PS1_COLOR=${SAVCOL}; fi;
. ~/sh/cmssw_ps1; . ~/sh/d; . ~/sh/r; .  ~/sh/vg; 
#. ~/sh/ipy
alias ipy=ipython
ulimit -s unlimited
export src=$CMSSW_BASE/src
export bsrc=${CMSSW_RELEASE_BASE}/src
alias rd='pushd'
alias showtags="(cd $CMSSW_BASE/src; ls -1d */*/BuildFile.xml */*/python | sed 's+/BuildFile.xml\|/python++' | sort | uniq)"
export PATH=~/bin/:${PATH}

alias psc="ps x | grep 'cmsRun\|combine\|tmp_heppy.py' | grep -v grep"
function dasql {
   q="$1"; shift;
   dasgoclient --query="$q" $*
}

test -d /data/gpetrucc/tmp && export TMPDIR=/data/gpetrucc/tmp 
export X509_USER_PROXY=/afs/cern.ch/user/g/gpetrucc/priv/proxy
