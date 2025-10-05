![Credit: 朧月](mascot.jpg)

# Milestone 0 IF2130 Sistem Operasi - 2025/2026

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

1. [Deskripsi Singkat](#-deskripsi-singkat)
2. [Cara Menjalankan](#-cara-menjalankan)
3. [Fitur yang Dibuat](#-fitur-yang-dibuat)
4. [Struktur Direktori](#-struktur-direktori)

---

## Deskripsi Singkat
Repository ini berisi hasil implementasi **Milestone 0 (Chapter 0)** Tugas Besar IF2130 Sistem Operasi 2025/2026.  
Tujuan milestone ini adalah membuat sistem operasi dasar 32-bit x86 yang:
- Dapat di-*boot* menggunakan GRUB,
- Menggunakan linker dan entrypoint,
- Memiliki kernel yang berjalan di Protected Mode,
- Mengimplementasikan **Global Descriptor Table (GDT)** yang valid.

---

## Cara Menjalankan

### 1. Build ISO
Jalankan perintah berikut di terminal WSL (Ubuntu):
```bash
make iso
```
### 2. Jalankan di QEMU
Gunakan perintah berikut untuk menjalankan kernel:
```bash
qemu-system-i386 -cdrom bin/OS2025.iso
```
---

## Fitur yang Dibuat

| Tahap | Fitur / Langkah | Deskripsi |
|:------|:----------------|:-----------|
| **0.1 Tools Preparation** | Instalasi dan konfigurasi toolchain | Menginstal dan menyiapkan `gcc`, `nasm`, `qemu`, `make`, dan `genisoimage` untuk kompilasi sistem operasi 32-bit. |
| **0.2.1 C Kernel & Linker** | Implementasi kernel dasar dan linker script | Membuat file `kernel.c`, `kernel-entrypoint.s`, dan `linker.ld` agar kernel dapat di-compile dan dijalankan pada alamat 1 MB (0x00100000). |
| **0.2.2 Image Creation & Automation** | Automasi build sistem dan pembuatan ISO | Menambahkan aturan di `Makefile` untuk mengompilasi kernel, membuat struktur folder `iso/boot/grub/`, dan menghasilkan file bootable `OS2025.iso`. |
| **0.2.3 Running OS in QEMU** | Menjalankan kernel melalui GRUB di QEMU | Menguji hasil build dengan `qemu-system-i386` dan memastikan kernel berjalan stabil (tampilan layar hitam menandakan kernel berhasil loop). |
| **0.3.1 Segment Descriptor** | Menyusun struktur data Segment Descriptor | Melengkapi struktur `SegmentDescriptor` di `gdt.h` sesuai diagram Intel Manual (64-bit lengkap dengan bit-field). |
| **0.3.2 GDT & GDTR Definition** | Implementasi Global Descriptor Table (GDT) dan GDTR | Mendefinisikan tabel `global_descriptor_table` dan register `GDTR` di `gdt.c`, serta mengatur segment descriptor untuk kode dan data kernel. |
| **0.3.3 Load GDT** | Memuat GDT ke CPU | Memanggil prosedur `load_gdt(&_gdt_gdtr)` di `kernel_setup()` untuk mengaktifkan segmentasi memori di Protected Mode. |

---

## Struktur Direktori

```bash
.vscode/                     
├── launch.json
├── tasks.json
├─ settings.json
.kit/
├─ ch1/
├─ ch2/
├─ ch3/
├─ ch4/
bin/
├─ .gitignore
├─ kernel
├─ kernel.o
├─ gdt.o
├─ kernel-entrypoint.o
├─ OS2025.iso
other/
├─ grub1
src/
├─ header/
│  ├─ kernel-entrypoint.h
│  ├─ cpu/
│  │  ├─ gdt.h
│  ├─ stdlib/
│  │  ├─ string.h
├─ stdlib/
│  ├─ string.c
├─ kernel-entrypoint.s
├─ gdt.c
├─ kernel.c
├─ linker.ld
├─ menu.lst
.gitignore
makefile
README.md
 
```                  