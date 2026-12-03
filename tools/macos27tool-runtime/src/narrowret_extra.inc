/* Hand-maintained additions to narrowret_gen.inc, in its format (arm64 view: B bool, c/C signed/unsigned char,
 * s/S signed/unsigned short), sorted by symbol, never repeating a generated entry (tests/host/narrowret.c).
 * Keys are Mach-O symbol names, as in the generated table (C name + leading underscore).
 * For imported functions with a 1- or 2-byte result that the generator cannot see because no SDK header
 * declares them (private frameworks). Add one only with evidence: the native x86_64 build leaves the upper
 * bits of the result dirty, and an arm64 caller reads them (Apple's arm64 callee extends to 32 bits).
 */
    /* CoreGraphics/SkyLight _CPSEqualProcess (C name; Mach-O symbol carries one more underscore).
     * Native x86_64 returns a 1-byte Boolean in al while leaving bits 8..63 of rax dirty (e.g.
     * 0x021dfff84a2ae900 for unequal PSNs, al=0x00, w0=0x4a2ae900). arm64e Dock tests all of w0
     * (cbnz w0 in handleApplicationDeathNotification:time:data:asn:, plus 9 other call sites), so
     * every unrelated process exit matched the first running Dock tile and stripped running-app
     * indicator dots one by one across the Dock (docs/ISSUES.md). */
    {"__CPSEqualProcess", 'B'},
    /* IconServices _ISProcessIsRoot (C name; Mach-O symbols carry one more underscore, like every key here).
     * eax keeps SessionGetInfo's session attribute bits above the bool in al (movl -0x14(%rbp),
     * %eax; orb %cl,%al; andb $1,%al: 25G342 x86_64h, 0x7ff814ac9476). iconservicesagent tests all of w0
     * (cbz w0), so once the login session was initialized it believed it ran as root and rejected every
     * peer: no icons anywhere, Finder retrying at ~170 % CPU (PC log boot-0804, docs/ISSUES.md). */
    {"__ISProcessIsRoot", 'B'},
