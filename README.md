![Credit: 朧月](mascot.jpg)

# Milestone 2 IF2130 Sistem Operasi - 2025/2026

**Kelompok:** factOS

## Anggota Kelompok

| No | Nama Lengkap | NIM |
|:--:|---------------|:----|
| 1 | Natanael I Manurung | 13524021 | 
| 2 | Niko Samuel Simanjuntak | 13524029 | 
| 3 | Irvin Tandiarrang Sumual | 13524030 | 
| 4 | Arina Azka | 13524049 | 

---

## Daftar Isi

1. [Deskripsi Singkat](#deskripsi-singkat)
2. [Cara Menjalankan](#cara-menjalankan)
3. [Fitur yang Dibuat](#fitur-yang-dibuat)
4. [Struktur Direktori](#struktur-direktori)

---

## Deskripsi Singkat
Repository ini berisi hasil implementasi **Milestone 2 (Chapter 2)** Tugas Besar IF2130 Sistem Operasi 2025/2026.  
Tujuan milestone ini adalah untuk mengimplementasikan subsistem File System berbasis EXT2 (Second Extended File System) dengan beberapa modifikasi untuk penyederhanaan.

---

## Cara Menjalankan

### 1. Membuat Disk Image (Sekali Saja)
Jalankan perintah berikut untuk membuat media penyimpanan permanen sistem operasi:
```bash
make disk
```
Perintah ini akan membuat file bin/storage.bin berukuran 4 MiB yang digunakan sebagai HDD virtual oleh QEMU.
File ini akan menjadi lokasi penyimpanan data pada file system EXT2.
Catatan:
Jalankan make disk hanya sekali di awal.
Jika dijalankan ulang, isi file system sebelumnya akan hilang karena image baru dibuat ulang.
### 2. Build ISO
Jalankan perintah berikut di terminal WSL (Ubuntu):
```bash
make iso
```
### 3. Jalankan di QEMU
Gunakan perintah berikut untuk menjalankan kernel:
```bash
qemu-system-i386 -cdrom bin/OS2025.iso
```
---

## Fitur yang Dibuat
| Tahap | Fitur / Langkah | Deskripsi |
| :-----| :---------------| :---------|
| **2.1 Disk Driver** | IImplementasi driver ATA berbasis PIO | Mengimplementasikan driver ATA (Advanced Technology Attachment) menggunakan mode Programmed I/O (PIO) untuk membaca dan menulis blok data ke media penyimpanan non-volatile. Driver menyediakan fungsi `read_blocks()` dan `write_blocks()` dengan skema Logical Block Addressing (LBA). |
| **2.2 Disk Image** | Integrasi media penyimpanan persistensi | Menambahkan recipe `disk` pada Makefile untuk membuat disk image `storage.bin` berukuran 4 MiB menggunakan `qemu-img`. Image ini dihubungkan ke QEMU sebagai HDD virtual agar hasil penulisan file system bersifat persisten. |
| **2.3 Volatile & Non-Volatile Memory** | Pemisahan memori sementara dan permanen | Menjelaskan perbedaan antara RAM (volatile) dan storage (non-volatile). Kode yang ditulis memanfaatkan konsep ini untuk membedakan data sementara di memori dengan data permanen pada disk. |
| **2.4 FS: Design of EXT2 – IF2130 Edition** | Desain struktur dan perilaku file system | Mendesain sistem file EXT2-IF2130 Edition, mencakup superblock, block group descriptor, inode, dan directory entry. Struktur ini menentukan cara alokasi blok, metadata, dan relasi antar-file serta direktori. |
| **2.5 FS: Initializer** | Inisialisasi file system dan superblock | Mengimplementasikan prosedur inisialisasi file system (`create_ext2()`, `is_empty_storage()`, dan `initialize_filesystem_ext2()`) untuk membuat signature, superblock awal, serta struktur dasar pada disk kosong. |
| **2.6 FS: CRUD** | Implementasi operasi dasar file system | Mengimplementasikan empat operasi utama: `read()`, `read_directory()`, `write()`, dan `delete()`. Semua operasi menggunakan struktur `EXT2DriverRequest` dan memperhatikan validasi tipe, ukuran buffer, serta integritas data. |
| **2.7 Extras: Hardware** | Pembahasan tambahan terkait hardware | Menjelaskan konsep lanjutan seperti Direct Memory Access (DMA), device recognition & hot-plug, serta kaitan file system dengan digital forensic dan fenomena fragmentasi pada media penyimpanan. |

---

## Struktur Direktori

```bash
.vscode/                     
├─ launch.json
├─ tasks.json
├─ settings.json
.kit/
bin/
other/
├─ grub1
src/
├─ header/
│  ├─ kernel-entrypoint.h
│  ├─ cpu/
│  │  ├─ gdt.h
│  │  ├─ idt.h
│  │  ├─ portio.h 
│  │  └─ interrupt.h
│  ├─ driver/
│  │  ├─ disk.h
│  │  └─ keyboard.h
│  ├─ text/
│  │  └─ framebuffer.h
│  ├─ filesystem/
│  │  └─ ext2.h
│  └─ stdlib/
│     └─ string.h
├─ stdlib/
│  └─ string.c
├─ cpu/
│  ├─ gdt.c
│  ├─ idt.c
│  ├─ portio.c 
│  ├─ interrupt.c
│  └─ intsetup.s
├─ driver/
│  ├─ disk.c
│  └─ keyboard.c
├─ text/
│  └─ framebuffer.c
├─ filesystem/
│  └─ ext2.c
├─ kernel-entrypoint.s
├─ kernel.c
├─ linker.ld
├─ menu.lst
.gitignore
makefile
README.md
mascot.jpg
```                  
