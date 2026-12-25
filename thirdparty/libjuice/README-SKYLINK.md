libjuice by Paul-Louis Ageneau, Mozilla Public License 2.0 (LICENSE), commit 933814f4.
Two files are changed, src/agent.h and src/agent.c: connection checks run for about 10 minutes
instead of 39.5 seconds, so there is time to send the reply code. The changes are marked "SkyLink change".
