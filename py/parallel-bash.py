#!/usr/bin/env python3
import subprocess, multiprocessing
from optparse import OptionParser
parser = OptionParser(usage="usage: %prog commands-file ")
parser.add_option("-j", dest="jobs", default=4,  type="int", help="parallel threads")
parser.add_option("-w", dest="warn", default=False,  action="store_true", help="Warn about failing commands")
(options, args) = parser.parse_args()
if len(args) != 1:
    parser.print_usage()
    exit(1)


def _run(command):
    try:
        ret = subprocess.run(command, shell=True, check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        print("Succeeded command %s" % command)
        return (command, True, ret.returncode)
    except:
        print("Failed command %s" % command)
        return (command, False, -1)

commands = [l.strip() for l in (open(args[0]) if args[0] != "-" else sys.stdin)]
if options.jobs > 0:
    print("Executing %d lines in %d queues" % (len(commands), options.jobs))
    pool = multiprocessing.Pool(options.jobs)
    ret = pool.imap(_run, commands, 1)
else:
    print("Executing %d lines sequentially" % (len(commands)))
    ret = map(_run, commands)
for row in sorted(ret):
    print("%-6s  %4d  %r" % (row[1], row[2], row[0]))
