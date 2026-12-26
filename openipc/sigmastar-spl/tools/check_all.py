#!/usr/bin/env python3
"""check_all.py --uboot DIR --qemu QEMU [--vendor DIR] [--out DIR] [-k REGEX] [-j N] [--list]

Every check of every family, on fresh builds. --vendor is the collection of vendor loaders
(<family>/ipl-<md5>.bin), without it the checks that compare with one are left out and named.
--uboot is OpenIPC's U-Boot tree with openipc/ and the images in output/.
Logs are left in the output directory. A check fails by its exit code or a time limit.
"""
import argparse
import os
import re
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

from ifado_nor import vendor_nor

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
LIMIT = 3600
MISSING = '/no-vendor-files'
# Ifado's images have our stage only, these are the two to compare with
IFADO = {'ssc373': ('1d3e027b', '175367f5'), 'ssc375': ('b3aba10d', '3a59f57d')}

# directory: (SOC, CONFIG); "all" and "nochain" are make's targets
BUILDS = {
    'infinity6c-opts/continuous': ('infinity6c', 'NAND=1 NAND_CONTINUOUS=1'),
    'infinity6c-opts/writes': ('infinity6c', 'NAND=1 NAND_BBT=1 NAND_SCRUB=1 NAND_TABLE_UPDATE=1'),
    'infinity6c-opts': ('infinity6c', 'NAND=1'),
    'infinity6c-sd': ('infinity6c', 'SD=1'), 'infinity6c-sd2': ('infinity6c', 'SD=2'),
    'infinity6e-sd': ('infinity6e', 'SD=1'),
    'infinity3-sd': ('infinity3', 'SD=1'), 'infinity2m-sd': ('infinity2m', 'SD=1'),
    'infinity6-sd': ('infinity6', 'SD=2 UART_LOAD=0'), 'infinity6b0-sd': ('infinity6b0', 'SD=1 UART_LOAD=0'),
    'mercury6-sd': ('mercury6', 'SD=1'), 'ifado-sd': ('ifado', 'SD=1 UART_LOAD=0'),
    'ifado-sd2': ('ifado', 'SD=2 UART_LOAD=0'),
    'infinity2m-crypt': ('infinity2m', 'AUTH=1 DECRYPT=2'),
    'infinity6b0-auth': ('infinity6b0', 'AUTH=1'), 'infinity6-auth': ('infinity6', 'AUTH=1'),
    'infinity6b0-hash': ('infinity6b0', 'AUTH=1 AUTH_KEY_HASH=1 CHAIN_CUST=1'),
    'infinity6b0-nand': ('infinity6b0', 'NAND=1 PARTS=1'),
    'infinity6-set1': ('infinity6', 'DDR_SET=1'), 'infinity6-set2': ('infinity6', 'DDR_SET=2'),
    'infinity6c-update': ('infinity6c', 'FLASH_TABLE_UPDATE=1'),
    'infinity6-nand': ('infinity6', 'NAND=1 PARTS=1'),
    'ifliegen': ('ifliegen', 'TFA=1'), 'ifliegen-psci': ('ifliegen', ''),
    'iford-otp': ('ssc029b', 'EFUSE_SERVICE=1'), 'iford-od': ('ssc029b', 'OVERDRIVE=1 PARTS=1'),
    'iford-tee': ('ssc029a', 'OPTEE=1'), 'ssc029b/FAST_BOOT=3': ('ssc029b', 'FAST_BOOT=3'),
    **{x + '-full': (x, 'BL31=2 PM51=1') for x in (
        'pioneer5', 'pioneer5-nanya-8g', 'pioneer5-nanya-16g', 'pioneer5-samsung-16g')},
}
PLAIN = ('infinity3 msc313e msc316dc msc316dm infinity2m infinity6 infinity6b0 infinity6e infinity6c '
         'mercury6 ifado ssc029a ssc029b ssc029c infinity7 infinity7-lpddr4 pioneer5').split()
FAMILIES = ('infinity3 infinity2m infinity6 infinity6b0 infinity6e infinity6c infinity7 pioneer5 '
            'ifado iford ifliegen mercury6').split()
FULL = 'infinity6c ifado ifliegen ssc029b'.split()


def checks(a):
    v, o = a.vendor, a.out
    nor = lambda soc: '%s/nor/%s.bin' % (o, soc)
    nand = lambda soc: '%s/output/u-boot-%s-nand.bin' % (a.uboot, soc)
    b = lambda n: '%s/%s' % (o, n)
    stock = lambda soc: nor(soc + '-vendor') if a.vendor != MISSING else MISSING
    q = ['--qemu', a.qemu]
    port = iter(range(46700, 47900, 20))
    out = lambda n: ['--out', b('work-' + n)]

    def hand(tool, soc, machine, *more):
        return [tool, nor(soc), *more, *q, '--machine', machine, '--port', str(next(port))]

    jobs = {
        'infinity3 builds': ['infinity3_check', v + '/infinity3', '--runs', '6'],
        'infinity2m builds': ['infinity2m_compare', v + '/infinity2m', b('work-i2m'), '--runs', '15'],
        'infinity2m crypt': ['infinity2m_crypt', v + '/infinity2m', b('infinity2m-crypt')],
        'infinity6b0 crypt': ['infinity6_crypt', v, b('infinity6b0-auth'), b('infinity6-auth'),
                              b('infinity6b0-hash')],
        'infinity6e builds': ['infinity6e_builds', v + '/infinity6e',
                              v + '/infinity6e/ipl-4662ada3.bin', '--runs', '4', '--stress', '2'],
        'infinity6c builds': ['infinity6c_builds', v + '/infinity6c', '--runs', '2', '--stress', '2',
                              *out('6c')],
        'infinity6c boot': ['bootcheck', nor('ssc377'), b('infinity6c')],
        'infinity6c fastboot': ['infinity6c_fastboot', nor('ssc377'), v + '/infinity6c', *out('6cfb')],
        'mercury6 builds': ['mercury6_builds', *('%s/mercury6/%s.bin' % (v, x) for x in (
            'ipl-9b5265c1', 'repaired-76ee00a6', 'ipl-42937056', 'ipl-9ef07d5c')),
            '--runs', '2', '--stress', '6', *out('m6')],
        'mercury6 boot': ['mercury6_check', v + '/mercury6/ipl-9b5265c1.bin', nor('ssc359g'),
                          *out('m6c')],
        'ifado builds': ['ifado_builds', v + '/ifado', '--runs', '2', *out('ifado')],
        'ifado boot': ['ifado_bootcheck', stock('ssc375'), b('ifado')],
        'ifado DDR2 boot': ['ifado_bootcheck', stock('ssc373'), b('ifado'), '--bond', '0x00'],
        'ifado auth': ['ifado_auth', stock('ssc375'), b('ifado')],
        'ifado fuses': ['ifado_otp', v + '/ifado/ipl-b3aba10d.bin', b('ifado/everything')],
        'ifliegen builds': ['ifliegen_builds', v + '/ifliegen', '--runs', '2', '--jobs', '4',
                            *out('ifl')],
        'ifliegen boot': ['ifliegen_bootcheck', nor('ssc034a'), b('ifliegen')],
        'ifliegen auth': ['ifliegen_auth', nor('ssc034a'), b('ifliegen')],
        'ifliegen slots': ['ifliegen_slots', nor('ssc034a'), v + '/ifliegen', *out('ifls')],
        'ifliegen stores': ['ifliegen_stores', '--nor', nor('ssc034a'), '--nand', nand('ssc034a'),
                            *q, *out('iflst')],
        'ifliegen systems': ['ifliegen_systems', nor('ssc034a'), nor('ssc034b'), v + '/ifliegen',
                             *q, *out('iflsy')],
        'ifliegen monitor': ['ifliegen_monitor', a.uboot + '/openipc/ifliegen-tf-a.bin', b('ifliegen-psci')],
        'ifliegen calls': ['ifliegen_calls', nor('ssc034a'), *q, *out('iflca')],
        'iford builds': ['iford_builds', v + '/iford', '--runs', '3', '--jobs', '6', *out('iford')],
        'iford boot': ['iford_bootcheck', nor('ssc029b'), b('ssc029b')],
        'iford auth': ['iford_auth', nor('ssc029b'), b('ssc029b')],
        'iford fuses': ['iford_otp', v + '/iford/ipl-2e28526e.bin', b('iford-otp')],
        'iford overdrive': ['iford_overdrive', nor('ssc029b'), v + '/iford/ipl-2e28526e.bin',
                            b('iford-od')],
        'iford second core': ['iford_second', nor('ssc029b'), v + '/iford', b('ssc029b')],
        'iford slots': ['iford_slots', nor('ssc029b'), v + '/iford', *out('ifos')],
        'iford stores': ['iford_stores', '--nor', nor('ssc029a'), '--nand', nand('ssc029a'), *q,
                         *out('ifost')],
        'iford systems': ['iford_systems', nor('ssc029b'), v + '/iford', *q, *out('ifosy')],
        'iford OP-TEE': ['iford_tee', nor('ssc029a'), nand('ssc029a'), v + '/iford', b('iford-tee')],
        'NAND boot': ['nand_check', a.uboot + '/openipc', b('infinity6c-opts'), '-j', '5',
                      '--seeds', '12'],
        'NAND formats': ['nand_formats', a.uboot + '/openipc', '-j', '5', '--seeds', '8'],
        'NAND writes': ['nand_writes', a.uboot + '/openipc', b('infinity6c-opts'), '-j', '4'],
        'SD': ['sd_check', v], 'eMMC': ['sd_emmc_check', v], 'USB': ['sd_usb_check', v],
        'headers': ['header_check'] + ([] if v == MISSING else [v]) + [
            '%s=%s' % (x, b(('ssc029a' if x == 'iford' else x) + '/ipl.bin')) for x in FAMILIES] + [
            '%s=%s' % (x, b(d + '/ipl.bin')) for x, d in (('iford', 'iford-tee'), ('ifliegen', 'ifliegen-psci'))],
        'FAT': ['sd_fat_test'], 'SD in QEMU': ['sd_qemu', *q],
        'infinity6c SD boot': ['sd_qemu', *q, '--machine', 'ssc377', nor('ssc377'),
                               b('infinity6c-sd/ipl.bin'), b('infinity6c-sd2/ipl.bin')],
        'infinity6e SD boot': ['sd_qemu', *q, '--machine', 'ssc338q', nor('ssc338q'),
                               b('infinity6e-sd/ipl.bin')],
    }
    for s, x in ('ssc373', '0x14'), ('ssc375', '0x18'):
        jobs[s + ' SD boot'] = ['sd_qemu', *q, '--machine', '%s,bond=%s' % (s, x), nor(s),
                                b('ifado-sd/ipl.bin'), b('ifado-sd2/ipl.bin')]
    for f, m in (('infinity3', 'msc316dm'), ('infinity2m', 'ssd202d'), ('infinity6', 'ssc325,bond=0x05'),
                 ('infinity6b0', 'ssc337de,bond=0x15'), ('mercury6', 'ssc359g')):
        jobs[f + ' SD boot'] = ['sd_qemu', *q, '--machine', m, nor(m.split(',')[0]),
                                b(f + '-sd/ipl.bin'),
                                *(['--index', '0', '1'] if f == 'infinity6' else [])]
    for f, name, ipl, cust, d in (
            ('infinity7', 'infinity7', '5f4dc265', 'a13ab09c', 'infinity7'),
            ('infinity7', 'infinity7-lpddr4', '07125b8b', '91a01297', 'infinity7-lpddr4'),
            ('pioneer5', 'pioneer5', '37fd8edf', '0347bacd', 'pioneer5-full'),
            ('pioneer5', 'pioneer5-nanya-8g', 'e33a185c', '26614751', 'pioneer5-nanya-8g-full'),
            ('pioneer5', 'pioneer5-nanya-16g', 'df937bac', '6265667a', 'pioneer5-nanya-16g-full'),
            ('pioneer5', 'pioneer5-samsung-16g', '10b6e9fe', 'fce823c8', 'pioneer5-samsung-16g-full')):
        ipl, cust = '%s/%s/ipl-%s.bin' % (v, f, ipl), '%s/%s/cust-%s.bin' % (v, f, cust)
        jobs[name + ' build'] = ['compare', ipl, '--soc', f, '--build', b(d), '--runs', '10']
        jobs[name + ' boot'] = ['infinity7_board', ipl, cust, '--soc', f, '--build', b(d), '--driver']
    for f in 'infinity6b0', 'infinity6':
        jobs[f + ' builds'] = ['infinity6_builds', '--soc', f, '--vendor', '%s/%s' % (v, f),
                               '--build', b(f), '--runs', '6']
    for f, socs in ('infinity6b0', 'ssc335 ssc337 ssc337de ssc333'), ('infinity6', 'ssc325 ssc325de ssc327de'):
        jobs[f + ' prompts'] = ['infinity6_boot', *q, '--port', str(next(port))] + [
            '%s=%s=%s' % (s, nor(s), b(f + '/ipl.bin')) for s in socs.split()]
    for f, s in ('infinity6b0', 'ssc335'), ('infinity6', 'ssc325'):
        if os.path.exists(nand(s)):
            jobs[f + ' NAND prompts'] = ['infinity6_boot', *q, '--port', str(next(port)), '--nand',
                                         '%s=%s=%s' % (s, nand(s), b(f + '-nand/ipl.bin'))]
    for s in 'msc313e', 'msc316dc', 'msc316dm':
        jobs[s + ' hand-off'] = hand('infinity3_handoff', s, s, b(s + '/ipl.bin'))
    for s in 'ssd201', 'ssd202d', 'ssr621q':
        jobs[s + ' hand-off'] = hand('infinity2m_handoff', s, s, b('infinity2m/ipl.bin'))
    for s in 'ssc30kd', 'ssc30kq', 'ssc338q':
        jobs[s + ' hand-off'] = hand('infinity6e_handoff', s, s, b('infinity6e/ipl.bin'))
    for s in 'ssc377', 'ssc378de':
        jobs[s + ' hand-off'] = hand('handoff', s, s, b('infinity6c-update/ipl.bin'))
    for x in '0x00', '0x27':
        jobs['ssc359g %s hand-off' % x] = ['mercury6_handoff', nor('ssc359g'), b('mercury6/ipl.bin'),
                                           *q, '--bond', x, '--port', str(next(port))]
    for s, bonds in ('ssc375', '18 15 11 10 14'), ('ssc373', '00 04 10 14 18'):
        for x in bonds.split():
            jobs['%s %s hand-off' % (s, x)] = [
                'ifado_handoff', stock(s), b('ifado/ipl.bin'), *q, '--machine', '%s,bond=0x%s' % (s, x),
                '--port', str(next(port))]
    for s in 'ssc034a', 'ssc034b':
        jobs[s + ' hand-off'] = hand('ifliegen_handoff', s, s, b('ifliegen-psci/ipl.bin'))
    for s, m in ('ssc029a', 'ssc029a'), ('ssc029b', 'ssc029b,bond=0x10'), ('ssc029c', 'ssc029b'):
        jobs[s + ' hand-off'] = hand('iford_handoff', s, m, b(s + '/ipl.bin'))
    return jobs


def make(a, name, soc, config='', target=()):
    r = subprocess.run(['make', '--no-print-directory', '-C', TOP, 'SOC=' + soc,
                        'OUT=%s/%s' % (a.out, name), *(['CONFIG=' + config] if config else []),
                        *target], capture_output=True, text=True)
    if r.returncode:
        sys.exit('%s does not build:\n%s' % (name, (r.stdout + r.stderr)[-2000:]))


def run(a, name, cmd):
    start = time.time()
    log = '%s/log/%s.txt' % (a.out, name.replace(' ', '-'))
    with open(log, 'w') as f:
        try:
            ret = subprocess.run([sys.executable, '-B', '%s/%s.py' % (HERE, cmd[0]), *cmd[1:]],
                                 stdout=f, stderr=subprocess.STDOUT, cwd=TOP, timeout=LIMIT,
                                 env=dict(os.environ, TMPDIR=a.out + '/tmp')).returncode
        except subprocess.TimeoutExpired:
            ret = 'time limit'
    with open(log, errors='replace') as f:
        last = ([x.strip() for x in f if x.strip()] or [''])[-1]
    print('%-26s %-6s %4d s  %s' % (name, 'ok' if ret == 0 else 'FAILED', time.time() - start,
                                    last[:150]), flush=True)
    return ret == 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    p.add_argument('--vendor', default=MISSING)
    p.add_argument('--uboot', required=True)
    p.add_argument('--qemu', required=True)
    p.add_argument('--out', default='build/check')
    p.add_argument('-k', default='')
    p.add_argument('-j', type=int, default=max(2, (os.cpu_count() or 4) // 5))
    p.add_argument('--list', action='store_true')
    a = p.parse_args()
    for x in 'vendor', 'uboot', 'qemu', 'out':
        setattr(a, x, os.path.abspath(getattr(a, x)))
    jobs = {n: c for n, c in checks(a).items() if re.search(a.k, n)}
    left = [n for n, c in jobs.items() if any(MISSING in x for x in c)]
    if left:
        print('left out without --vendor: ' + ', '.join(left))
    jobs = {n: c for n, c in jobs.items() if n not in left}
    if a.list:
        print('\n'.join(jobs))
        return
    for d in 'nor', 'log', 'tmp':
        os.makedirs('%s/%s' % (a.out, d), exist_ok=True)
    for f in os.listdir(a.uboot + '/output'):
        m = re.fullmatch(r'u-boot-(\w+)-nor\.bin', f)
        if m:
            with open('%s/output/%s' % (a.uboot, f), 'rb') as i, \
                    open('%s/nor/%s.bin' % (a.out, m[1]), 'wb') as o:
                o.write(i.read().ljust(16 << 20, b'\xff'))
    for s, (ipl, cust) in IFADO.items():
        at = '%s/nor/%s.bin' % (a.out, s)
        if a.vendor == MISSING or not os.path.exists(at):
            continue
        with open(at, 'rb') as i, open('%s/nor/%s-vendor.bin' % (a.out, s), 'wb') as o, \
                open('%s/ifado/ipl-%s.bin' % (a.vendor, ipl), 'rb') as x, \
                open('%s/ifado/cust-%s.bin' % (a.vendor, cust), 'rb') as y:
            o.write(vendor_nor(i.read(), x.read(), y.read()))
    with ThreadPoolExecutor(8) as ex:
        todo = [(n, n) for n in PLAIN] + [(n, s, c) for n, (s, c) in BUILDS.items()]
        todo += [(n, *BUILDS.get(n, (n, '')), ('everything', 'nochain')) for n in FULL]
        list(ex.map(lambda x: make(a, *x), todo[:len(PLAIN)]))
        list(ex.map(lambda x: make(a, *x), todo[len(PLAIN):]))
    with ThreadPoolExecutor(a.j) as ex:
        ok = list(ex.map(lambda x: run(a, *x), jobs.items()))
    print('%d checks, %d failed' % (len(ok), ok.count(False)))
    sys.exit(ok.count(False) > 0)


if __name__ == '__main__':
    main()
