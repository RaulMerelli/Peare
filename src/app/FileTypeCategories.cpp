#include "FileTypeCategories.h"

namespace pearegui {

const std::array<FileTypeCategory, 10> fileTypeCategories = {{
    {"archive", "Archives and packages", "archive.ico",
     "zip;zipx;jar;war;ear;aar;apk;apks;aab;epub;docx;xlsx;pptx;odt;ods;odp;ipa;ipsw;xpi;"
     "nupkg;snupkg;whl;vsix;cbz;kmz;zap;tar;tgz;tbz;tbz2;txz;tlz;rar;7z;arj;lha;lzh;"
     "cab;chm;wpi;rpm;deb;udeb;cpio;xar;wad;asar;appx;msix;appxbundle;xap;gz;gzip;bz2;"
     "bzip2;xz;lzma;zst;z;uue;uu;ace;alz;arc;ark;pak;pack;pack2;lz;"},
    {"disk", "Disk images", "disk.ico",
     "vmdk;vhd;vhdx;vdi;qcow;qcow2;hdd;img;ima;vfd;dsk;imz;raw;dd;"},
    {"filesystem", "File systems", "disk.ico",
     "fat;fat12;fat16;fat32;exfat;ntfs;ext;ext2;ext3;ext4;xfs;jfs;hpfs;btrfs;squashfs;"
      "cramfs;lfs;littlefs;spiffs;jffs2;jffs;erofs;minix;romfs;hfs;hfsx;udf;swap;lvm;"},
    {"optical", "CD and DVD images", "optical.ico", "iso;bin;cue;mdf;mds;dmg;udf;"},
    {"font", "Fonts", "font.ico",
     "fnt;fon;font;ttf;ttc;otf;dfont;woff;woff2;eot;bdf;pcf;snf;dwf;afm;pfm;pfa;pfb;"
     "type1;type3;ofm;shp;shx;sfn;psf;psfu;psf1;psf2;pk;vfont;fb;bmf;"},
    {"image", "Images", "image.ico", "png;jpg;jpeg;pcx;pcc;gif;bmp;tif;tiff;ico;cur;wmf;emf;webp;"},
    {"binary", "Executables and binary files", "archive.ico",
     "exe;dll;ocx;sys;efi;xbe;xex;pup;imgfs;fwf;fsf;msi;msm;msp;mst;pcp;cub;msg;"},
    {"text", "Text and source files", "text.ico",
     "txt;log;cfg;ini;xml;json;yaml;yml;csv;md;asm;c;cc;cpp;h;hpp;py;ps1;bat;cmd;sh;"
     "sql;html;css;js;ts;hex;ihex;resx;bcd;hiv;reg;"},
    {"backup", "Backups and deployment images", "disk.ico", "bkf;mtf;wim;swm;ffu;sdi;"},
    {"firmware", "Firmware and device images", "floppy.ico", "fw;rom;bin;img;ima;vfd;dsk;hex;ihex;fwf;fsf;"}
}};

}
