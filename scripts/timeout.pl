#!/usr/bin/perl
# timeout <seconds> <command> ..: what check-platform.sh needs of coreutils' timeout, for macOS, which has none.
# Exits with the command's code, 128 and its signal, or 124 when it has killed the command and its process group.
use strict; use warnings;
my $limit = shift; my $pid = fork; die "timeout: $!" unless defined $pid;
if (!$pid) { setpgrp(0, 0); exec @ARGV or do { print STDERR "timeout: $ARGV[0]: $!\n"; exit 127 } }
local $SIG{ALRM} = sub { kill 'KILL', -$pid; waitpid $pid, 0; exit 124 };
alarm $limit; waitpid $pid, 0;
exit($? & 127 ? 128 + ($? & 127) : $? >> 8);
