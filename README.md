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

1. [Deskripsi Singkat](#deskripsi-singkat)
2. [Cara Menjalankan](#cara-menjalankan)
3. [Fitur yang Dibuat](#fitur-yang-dibuat)
4. [Struktur Direktori](#struktur-direktori)

---

## Deskripsi Singkat
Repository ini berisi hasil implementasi **Milestone 1 (Chapter 1)** Tugas Besar IF2130 Sistem Operasi 2025/2026.  
Tujuan milestone ini adalah membuat sistem operasi dasar 32-bit x86 yang:
-
- Memiliki Driver Text Framebuffer yang dapat menampilkan teks ASCII ,
- Memiliki sistem interrupt yang sudah dimapping dalam **Interrupt Descriptor Table (IDT)**,
- Menghubungkan **Interrupt Service Routine (ISR)** dengan IDT,
- Mengimplementasikan driver keyboard 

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
| :-----| :---------------| :---------|
| **1.1 Text Framebuffer Driver** | Implementasi driver tampilan berbasis teks | Mengimplementasikan driver framebuffer berbasis teks 80×25 dengan *memory-mapped I/O* pada alamat `0xB8000`. Menyediakan fungsi `framebuffer_write()`, `framebuffer_set_cursor()`, dan `framebuffer_clear()` untuk menulis karakter ASCII dan mengatur posisi kursor. |
| **1.2 Interrupt Descriptor Table (IDT)** | Implementasi sistem interrupt dan ISR dasar | Membuat struktur `IDTGate` dan `IDTR`, lalu mengimplementasikan `set_interrupt_gate()` serta `initialize_idt()` untuk menangani interrupt. Menambahkan handler dummy untuk uji coba dengan `int $0x4` dan mengonfigurasi PIC melalui *IRQ remapping* agar CPU dapat menerima interrupt eksternal. |
| **1.3.1 IRQ1 - Keyboard Controller** | Aktivasi interrupt keyboard pada PIC | Mengaktifkan IRQ1 pada **PIC (Programmable Interrupt Controller)** menggunakan `activate_keyboard_interrupt()` agar CPU dapat menerima sinyal dari keyboard. Fungsi ini dipanggil setelah `initialize_idt()` dalam `kernel_setup()`. |
| **1.3.2 Keyboard ISR (Interrupt Service Routine)** | Penanganan interrupt input keyboard | Mengimplementasikan `keyboard_isr()` yang membaca *scancode* dari port `KEYBOARD_DATA_PORT`, mengonversinya ke karakter ASCII menggunakan `keyboard_scancode_1_to_ascii_map`, lalu menyimpannya ke buffer input. ISR bersifat non-blocking dan selalu melakukan `pic_ack()` untuk mengosongkan buffer controller. |
| **1.3.3 Keyboard Interface** | Pengelolaan status input keyboard | Menyediakan interface `keyboard_state_activate()`, `keyboard_state_deactivate()`, dan `get_keyboard_buffer()` untuk mengatur status pembacaan input dan mengambil karakter dari buffer. Semua fungsi memanipulasi struktur `keyboard_state`. |
| **1.3.4 Kernel Integration & Testing** | Integrasi driver keyboard dengan kernel utama | Menguji driver dengan loop pembacaan keyboard pada `kernel_setup()`. Input dari keyboard ditampilkan langsung ke framebuffer secara real-time, menandakan sistem operasi sudah mampu menerima input pengguna melalui interrupt. |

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
      ├─ idt.h
      ├─ interrupt.h
   ├─ driver/
      ├─ keyboard.h/
   ├─ text/
      ├─ framebuffer.h/
│  ├─ stdlib/
│  │  ├─ string.h
├─ stdlib/
│  ├─ string.c
├─ kernel-entrypoint.s
├─ intsetup.s
├─ gdt.c
├─ keyboard.c
├─ framebuffer.c
├─ idt.c
├─ interrupt.c
├─ kernel.c
├─ linker.ld
├─ menu.lst
.gitignore
makefile
README.md
 
```                  
