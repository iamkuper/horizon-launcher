/* Leave room for vita-elf-create's SCE import/module metadata before DATA. */
SECTIONS
{
  . += 0x2000;
}
INSERT AFTER .eh_frame;
