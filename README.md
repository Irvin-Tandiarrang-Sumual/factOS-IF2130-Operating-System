![Credit: 朧月](mascot.jpg)

# Milestone 1 IF2130 Sistem Operasi - 2025/2026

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
Repository ini berisi hasil implementasi **Milestone 1 (Chapter 1)** Tugas Besar IF2130 Sistem Operasi 2025/2026.  
Tujuan milestone ini adalah membangun lapisan kernel dasar yang dapat:
- Menampilkan teks ke layar melalui framebuffer driver,
- Mengelola Interrupt Descriptor Table (IDT),
- Melakukan PIC remapping agar interrupt perangkat dapat digunakan,
- Menangani keyboard interrupt (IRQ1) dan menampilkan scancode/karakter,
- Menginisialisasi GDT, IDT, dan ISR sehingga sistem berjalan penuh di Protected Mode.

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
| **1.1 Framebuffer Driver** | Implementasi penulisan karakter ke layar | Menulis fungsi `framebuffer_write()`, `framebuffer_clear()`, dan `framebuffer_set_cursor()` untuk output teks melalui video memory 0xB8000. |
| **1.2 Interrupt** | Inisialisasi dan pemanggilan interrupt | Menyusun struktur `IDTGate`, membuat fungsi `set_interrupt_gate()` dan `initialize_idt()`, serta memanggil `lidt` dan `sti` agar CPU dapat menangani interrupt. |
| **1.3 Keyboard Driver** | Menangani input dari keyboard | Ditambahkan driver keyboard yang membaca scancode dari port I/O `0x60`, mengonversinya menjadi karakter ASCII melalui `scancode_to_ascii()`, serta menyimpan hasilnya ke buffer. Fungsi `keyboard_isr()` menjadi interrupt handler untuk IRQ1 yang terdaftar pada IDT. |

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
other/
├─ grub1
src/
├─ header/
│  ├─ cpu/
│  │  ├─ gdt.h
│  │  ├─ idt.h
│  │  ├─ interrupt.h
│  │  ├─ portio.h
│  ├─ driver/
│  │  └─ keyboard.h
│  ├─ text/
│  │  └─ framebuffer.h
│  ├─ stdlib/
│  │  └─ string.h
│  └─ kernel-entrypoint.h
├─ stdlib/
│  ├─ string.c
├─ framebuffer.c
├─ idt.c
├─ interrupt.c
├─ intsetup.s
├─ kernel-entrypoint.s
├─ gdt.c
├─ kernel.c
├─ keyboard.c
├─ portio.c
├─ linker.ld
├─ menu.lst
.gitignore
makefile
README.md
 
```                  
