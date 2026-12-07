#!/usr/bin/env python3
from __future__ import print_function
import sys, os
import subprocess, multiprocessing, re
from math import ceil
from optparse import OptionParser
parser = OptionParser(usage="usage: %prog paths ")
parser.add_option("-j", dest="jobs", default=4,  type="int", help="parallel threads")
parser.add_option("-c", dest="chunks", default=8,  type="int", help="number of files in a single edmFileUtil --ls request")
parser.add_option("-w", dest="warn", default=False,  action="store_true", help="Warn about bad or corrupted files")
parser.add_option("-b", dest="basename", default=False,  action="store_true", help="Print out the basename instead of the full path")
(options, args) = parser.parse_args()
if len(args) == 0:
    parser.print_usage()
    exit(1)


def _run(files):
    sys.argv = [ "-b", "-n", "-l" ]
    import ROOT
    ROOT.gROOT.SetBatch(True)
    ROOT.gErrorIgnoreLevel = ROOT.kError
    ret = []
    for lfn in files:
        #tfile = ROOT.TNetXNGFile("root://eoscms//eos/cms"+lfn)
        #tfile = ROOT.TFile.Open("root://eoscms//eos/cms"+lfn)
        try:
            pfn = "/eos/cms"+lfn if lfn.startswith("/store") else lfn
            tfile = ROOT.TFile.Open(pfn)
            record = {}
            for T in "LuminosityBlocks", "Events":
                tree = tfile.Get(T)
                record[T] = tree.GetEntries() if tree else 0
            ret.append( record )
            tfile.Close()
            if options.warn and record["Events"] == 0: sys.stderr.write("Empty file %s: %s\n" % (pfn, record))
        except:
            if options.warn: sys.stderr.write("Error reading file "+pfn+"\n")
    return ret

usePatterns = any("*" in a for a in args)
maxPath, maxPatt = 10, 0
for arg in args:
    path, pattern = arg, ".*\\.root$"
    if usePatterns and ("*" in arg):
        path = os.path.dirname(arg)
        pattern = os.path.basename(arg)
    if options.basename: 
        path = os.path.basename(path.rstrip("/"))
    else:
        if path.startswith("/store"): path = "/eos/cms"+path
    maxPath = max(maxPath, len(path))
    maxPatt = max(maxPatt, len(pattern))
def fmtPath(path,pattern):
    if options.basename: 
        path = os.path.basename(path.rstrip("/"))
    else:
        if path.startswith("/store"): path = "/eos/cms"+path
    return "%*s  %*s  " % (-maxPath, path, -maxPatt, pattern) if usePatterns else  "%*s  " % (-maxPath, path)


for arg in args:
    path, pattern = arg, ".*\\.root$"
    if "*" in arg:
        path = os.path.dirname(arg)
        pattern = os.path.basename(arg).replace(".","\\.").replace("*",".*")+"$" 
    pfn = "/eos/cms"+path if path.startswith("/store") else path
    cpattern = re.compile(pattern)
    out = subprocess.check_output(["ls", "-l", pfn])
    files = []
    totsize = 0
    for line in out.decode().split("\n"):
        try:
            (ugo, repl, user, group, size, month, day, time, filename) = line.strip().split()
        except ValueError: 
            continue
        if int(repl) == 0 or int(size) < 10240:
             if re.match(cpattern,filename):
                 if options.warn: sys.stderr.write("Empty file %s/%s (size %d)\n" % (pfn, filename, int(size)))
             continue
        if re.match(cpattern,filename):
            files.append(pfn+"/"+filename)
            totsize += int(size) 
    if len(files) > 0:
        chunksize = options.chunks
        if len(files) < options.jobs * chunksize:
            chunksize = int(ceil(len(files)/float(options.jobs)))
        if chunksize == 0: chunksize = 1
        nchunks = int(ceil(len(files)/float(chunksize)))
        chunks = [ files[i:i+chunksize] for i in range(0,len(files),chunksize) ]
        if options.jobs:
            pool = multiprocessing.Pool(options.jobs)
            ret = sum(pool.map(_run, chunks), [])
        else:
            ret = sum(map(_run, chunks), [])
        keys = [ "LuminosityBlocks","Events" ]
        tot = dict([ (k,sum(r[k] for r in ret)) for k in keys ])
    else:
        tot = { 'LuminosityBlocks':0, 'Events':0 }
    print("%s\t%5d files, %6d lumis, %10d events, %8.3f Gb " % (
                fmtPath(pfn, pattern), 
                len(files), tot['LuminosityBlocks'], tot['Events'], totsize/(1024.0**3)))
    


