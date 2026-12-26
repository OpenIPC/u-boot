# The IPL's header, per die

What the mask ROM reads first. No mask ROM was dumped, so what exactly it checks is not known. What the vendor's images
look like is: 228 IPLs from cameras and SDKs. `tools/mkipl.py` writes ours in the same form and stops the build at
another one (`FORMS`); `tools/header_check.py VENDOR` holds that table against the vendor's files, `tools/header_check.py
ifado=ipl.bin` only one of ours against the table.

| offset | field | source |
|---|---|---|
| 0x00 | ARM branch to the code; the vendor's tool takes "header size" = 4 * byte 0 + 8 from it | add_ipl_header.py |
| 0x04 | `IPL_` | all |
| 0x08 | u16 size, times 16 if the version is 5 or more | add_ipl_header.py, U-Boot's flash driver |
| 0x0A | CID; 0 in all of version 4 | add_ipl_header.py |
| 0x0B | AUTH: 0xFA, 0xFB, 0x01, signature size; 0 in all of version 4 | add_ipl_header.py |
| 0x0C | CRC-16/MODBUS from 0x10 to the size; on the older dies the u32 sum of the words | measured |
| 0x0E | header version (`--mark`) | add_ipl_header.py |
| 0x0F | anti-rollback version; 0 in all of version 4 | add_ipl_header.py |
| 0x10-0x1F | version 4: AES IV of an encrypted IPL, else zeros or the text "FEDCBA9876543210" | key_proc.py, measured |
| size - 16 | version 4: 12 zeros and `_LPI`; a key goes in front of it | key_proc.py, measured |

| die | vendor IPLs | code from | 0x10-0x1F | trailer | check, version | sizes |
|---|---|---|---|---|---|---|
| infinity3 | 10, 3 of them odd | 0x10 | code | none | sum | 26392-31396 |
| infinity2m | 11 | 0x10 | code | none | sum | 18624-25696 |
| infinity6 | 6 | 0x10 | code | none | sum | 11872-16736 |
| infinity6b0 | 5 | 0x10 | code | none | sum | 15472-17888 |
| infinity6e | 34 | 0x20, one 0x10 | fuse service | none | sum | 13408-24000 |
| mercury6 | 4, 3 of them version 0 or half the size | 0x20 | fuse service | none | CRC, 3 | 19504-29696 |
| infinity6c | 53 | 0x30, service at 0x20 | free | `_LPI` | CRC, 4 | 22368-36224 |
| infinity7 | 2 | 0x30, service at 0x20 | free | `_LPI` | CRC, 4 | 20688-20976 |
| pioneer5 | 4 | 0x30, service at 0x20 | free | `_LPI` | CRC, 4 | 23072-25072 |
| ifado | 3 | 0x20 | free | `_LPI` | CRC, 4 | 29488-34544 |
| iford | 68 | 0x20 | free | `_LPI` | CRC, 4 | 29312-63872 |
| ifliegen | 28 | 0x20 | free | `_LPI` | CRC, 4 | 21808-58368 |

Ours is the same on the version 4 dies, and as big as the smallest one there. Without EFUSE_SERVICE the place of the service holds a plain return. On
infinity6e and mercury6 our code starts at 0x10 when there is no fuse service; one vendor IPL of infinity6e does too.

## Proven on a chip

Until December 2026 ours had code (or NOPs) at 0x10-0x1F and no trailer on all six version 4 dies, and was smaller than
any vendor IPL of its die. One Ifado board (a camera with an SSC375A, package strap 18, 64 MiB DDR2, 16 MiB NOR)
got both forms:

| image | the flash | answer |
|---|---|---|
| old form, 20336 bytes | read back: complete, at offset 0 | the mask ROM prints `E:CDSPI HDR ERR`, nothing else |
| new form: 0x10-0x1F free, code from 0x20, `_LPI`, filled up to 29488 bytes | the same board | starts from NOR at power-on and after a reboot from Linux, up to Linux |

So the mask ROM of ifado checks the form. **Not known**: which of the three changes it needs.

A camera with an SSC385 (ifliegen, 64 MiB DDR2, 16 MiB NOR) prints `TAIL ERR` and stops without the trailer. With `_LPI`
it starts, up to Linux, from an image of 23824 bytes that still had code at 0x10-0x1F: that part its mask ROM does not
check. The form with the code from 0x20 has not run on it yet. The other four dies have run neither; their vendor IPLs
have the same form, so they get the same change.

- `IPL_LEAST` fills ours with zeros up to the size of the smallest vendor IPL of the die. On ifado that also puts the
  flash tables right behind it, at the next 4 KiB, as in the cameras.
- The code begins with other instructions than the vendor's `ldr r7; ldr r6; str r6, [r7]; b`. That does not matter.
- Nor does a signature behind the IPL: Dahua's has one, Tiandy's and TP-Link's have none, ours has none.
- The vendor's IPL is less strict with IPL_CUST: only the magic and the size count there.

`HDR ERR` does not always mean the form: an SSC338Q says `SPI HDR ERR` when its boot area is half erased
(OpenIPC/firmware#1738). So read the flash back first. A chip with the secure boot fuse set says `AUTH ERR` when it
refuses the signature, says the SDK's guide for Iford, possibly at 38400 or 57600 baud.
