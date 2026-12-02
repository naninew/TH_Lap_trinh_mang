# IT4062 – BÀI TẬP TUẦN SỐ 8 – BÀI 1 (THỰC HÀNH LẬP TRÌNH MẠNG)
## THƯ MỤC NỘP BÀI: `Week_10`

- **Sinh viên:** Do Xuan Quy
- **MSSV:** 20235818
- **Môi trường chạy:** WSL (Kali Linux) / GCC (C11, POSIX-compliant, Non-blocking TCP Socket, `writev()`, `readv()`)
- **Tên file nén nộp bài:** `DoXuanQuy_20235818_HW8.zip` (hoặc `DoXuanQuy_20235818_HW10.zip`)
- **Nội dung:**
  - **Bài 1:** Ứng dụng tách xâu ký tự (chữ số / chữ cái / báo lỗi `Error`) qua **TCP Socket ở chế độ vào/ra Non-blocking**, sử dụng kỹ thuật **Scatter-Gather I/O** với `writev()` phía Server và `readv()` phía Client để gửi/nhận đồng thời 2 xâu kết quả.

---

## 1. Cấu trúc thư mục (`Week_10/`)

```text
Week_10/
├── Makefile          # Biên dịch ra server, client; dọn dẹp và đóng gói file nộp bài
├── README.md         # Tài liệu chi tiết: kiến trúc hệ thống, test thủ công & hướng dẫn demo Wireshark
├── server.c          # TCP Server non-blocking (fcntl O_NONBLOCK + poll), tách xâu và gửi bằng writev()
└── client.c          # TCP Client non-blocking (fcntl O_NONBLOCK + poll), nhập xâu và nhận bằng readv()
```

---

## 2. Hướng dẫn sử dụng Makefile & Đóng gói nộp bài

Tại thư mục `Week_10/` trên WSL Kali Linux:

| Lệnh Makefile | Tác dụng chi tiết |
|---|---|
| `make` hoặc `make all` | Biên dịch `server.c` và `client.c` với cờ `-Wall -Wextra -std=c11`, tạo ra 2 file thực thi chuẩn tên `server` và `client` |
| `make clean` | Xóa các file thực thi, file đối tượng (`*.o`), file tạm (`*.tmp`) và các file nén `.zip` |
| `make distclean` | Dọn dẹp sạch sẽ toàn bộ như `make clean` |
| `make package` (hoặc `make zip`) | Tự động chạy `clean`, sau đó đóng gói **CHỈ CÁC FILE MÃ NGUỒN VÀ MAKEFILE** (`Makefile`, `server.c`, `client.c`) vào **`DoXuanQuy_20235818_HW8.zip`** |
| `make package10` | Lệnh phụ đóng gói với tên **`DoXuanQuy_20235818_HW10.zip`** |

### Kiểm tra nội dung file nén trước khi nộp:
```bash
make package
unzip -l DoXuanQuy_20235818_HW8.zip
```
Kết quả chuẩn chỉ gồm đúng 3 file: `Makefile`, `server.c`, `client.c` (không chứa `.md`, `.o`, hay file thực thi nhị phân).

---

## 3. Kiến trúc và Logic Hệ thống

### 3.1. Chế độ vào/ra Non-blocking (`O_NONBLOCK` + `poll()`)
1. **Thiết lập Non-blocking cho Socket:**
   - Cả socket lắng nghe (`server_fd`), các socket kết nối phía Server (`client_fd`) và socket phía Client đều được chuyển sang chế độ non-blocking thông qua hàm `fcntl()`:
     ```c
     int flags = fcntl(fd, F_GETFL, 0);
     fcntl(fd, F_SETFL, flags | O_NONBLOCK);
     ```
   - Ở chế độ non-blocking, nếu chưa có dữ liệu đến (`recv`/`readv`) hoặc bộ đệm gửi tạm đầy (`send`/`writev`), lời gọi hệ thống không làm treo tiến trình mà trả về ngay `-1` với `errno = EAGAIN` hoặc `EWOULDBLOCK`.
2. **Xử lý sự kiện không nghẽn trên Server:**
   - Server kết hợp `O_NONBLOCK` với `poll()` để giám sát đồng thời `server_fd` và tối đa `MAX_CLIENTS` (128) kết nối client trong một vòng lặp đơn luồng:
     - Khi `server_fd` có `POLLIN`, Server gọi `accept()` trong vòng lặp cho tới khi nhận được `EAGAIN`/`EWOULDBLOCK` (đã chấp nhận hết hàng đợi kết nối).
     - Với mỗi `client_fd` có `POLLIN`, Server gọi `recv()` liên tục vào bộ đệm dòng riêng của từng phiên (`ClientSession.buf`) cho tới khi gặp `EAGAIN`. Khi gặp ký tự xuống dòng `\n`, Server tiến hành tách xâu và phản hồi ngay.
     - Nhờ có `ClientSession.buf`, Server xử lý an toàn cả trường hợp gói tin TCP bị phân mảnh (fragmentation) hoặc dính gói (coalescing).

### 3.2. Kỹ thuật Scatter-Gather I/O với `writev()` và `readv()`
1. **Vấn đề trên TCP Byte Stream:**
   - TCP là luồng byte không bảo toàn ranh giới thông điệp. Nếu Server gọi `writev()` gửi 2 xâu biến thiên độ dài liên tiếp mà không có ranh giới, `readv()` ở Client sẽ lấp đầy `iov[0]` trước rồi mới tới `iov[1]`, khiến cả 2 xâu bị dồn chung vào `iov[0]`.
2. **Giải pháp thiết kế 2 slot cố định (`SLOT_SIZE = 512` bytes):**
   - Server chuẩn bị 2 buffer độc lập:
     - `digits[512]`: chứa xâu các chữ số (hoặc `"Error"` nếu đầu vào chứa ký tự không hợp lệ).
     - `letters[512]`: chứa xâu các chữ cái (hoặc chuỗi rỗng `""` nếu chỉ có chữ số hoặc báo lỗi).
   - Server gắn 2 buffer vào mảng `struct iovec iov[2]` (`iov[0]` trỏ `digits`, `iov[1]` trỏ `letters`, mỗi phần tử dài 512 bytes) và gọi **`writev(fd, iov, 2)`** để đẩy đồng thời cả 2 buffer xuống kernel trong **1 lời gọi hệ thống duy nhất**.
   - Tổng kích thước phản hồi là `512 + 512 = 1024` bytes (< 1460 bytes TCP MSS), nên hệ điều hành đóng gói cả 2 xâu vào **duy nhất 1 TCP segment**!
   - Phía Client gọi **`readv(sockfd, iov, 2)`** (với `iov[0]` trỏ `digits[512]` và `iov[1]` trỏ `letters[512]`). Kernel tự động phân tách 512 byte đầu vào `digits` và 512 byte sau vào `letters`.
   - Client chỉ in các xâu khác rỗng:
     - Input `1ab23c` -> `digits="123"`, `letters="abc"` -> In ra 2 dòng: `123` và `abc`.
     - Input `123` -> `digits="123"`, `letters=""` -> In ra 1 dòng: `123`.
     - Input `abc` -> `digits=""`, `letters="abc"` -> In ra 1 dòng: `abc`.
     - Input `123abc#` -> `digits="Error"`, `letters=""` -> In ra: `Error`.

```mermaid
sequenceDiagram
    autonumber
    actor User
    participant Client as Client (O_NONBLOCK + readv)
    participant Server as Server (O_NONBLOCK + poll + writev)

    User->>Client: Nhập "1ab23c"
    Client->>Server: send("1ab23c\n")
    Server-->>Server: Tách thành digits="123", letters="abc"
    Server->>Client: writev(fd, [digits(512B), letters(512B)], 2) [1 TCP PSH,ACK 1024B]
    Client-->>Client: readv(fd, [digits(512B), letters(512B)], 2)
    Client->>User: Hiển thị "123" và "abc"
    User->>Client: Nhập xâu rỗng (Enter)
    Client->>Server: close(fd) -> TCP FIN
```

---

## 4. Hướng dẫn Chuẩn bị và Chạy Kiểm thử Thủ công trên WSL Kali Linux

### 4.1. Khởi động Server và Client
Mở **2 cửa sổ Terminal** trên WSL Kali Linux:

**Terminal 1 (Server):**
```bash
cd /mnt/d/HUST_Study/2026.1/TH_lap_trinh_mang/Do_Xuan_Quy_20235818/TH_Lap_trinh_mang/Week_10
make clean && make
./server 5500
```
*Server in ra: `Server listening on port 5500 (non-blocking)...`*

**Terminal 2 (Client):**
```bash
cd /mnt/d/HUST_Study/2026.1/TH_lap_trinh_mang/Do_Xuan_Quy_20235818/TH_Lap_trinh_mang/Week_10
./client 127.0.0.1 5500
```
*Client in ra: `Connected to 127.0.0.1:5500. Enter empty string to quit.`*

---

### 4.2. Danh sách 10 Ca Kiểm thử Thủ công (Manual Test Cases)

#### TEST 1: Kiểm tra tham số dòng lệnh Server (`./server`)
Tại một terminal khác, chạy lần lượt các lệnh sau:

| Lệnh gõ trên Terminal | Kết quả mong đợi | Giải thích |
|---|---|---|
| `./server` | `Usage: ./server <Port_Number>` | Thiếu tham số cổng |
| `./server 70000` | `Error: Invalid port number '70000'.` | Cổng vượt quá 65535 |
| `./server abc` | `Error: Invalid port number 'abc'.` | Cổng không phải số nguyên |
| `./server 80` | `Error: Invalid port number '80'.` | Cổng đặc quyền <= 1024 |

#### TEST 2: Kiểm tra tham số dòng lệnh Client (`./client`)
| Lệnh gõ trên Terminal | Kết quả mong đợi | Giải thích |
|---|---|---|
| `./client` | `Usage: ./client <IP_Addr> <Port_Number>` | Thiếu cả IP và Port |
| `./client 127.0.0.1` | `Usage: ./client <IP_Addr> <Port_Number>` | Thiếu Port |
| `./client 999.1.1.1 5500` | `Error: Invalid IPv4 address '999.1.1.1'.` | Sai định dạng IPv4 |
| `./client 127.0.0.1 5501` | `connect: Connection refused` | Server chưa bật ở cổng 5501 |

#### TEST 3 -> TEST 7: Các ca chuẩn theo bảng Input/Output của đề bài
Tại **Terminal 2** (khi Client đang kết nối tới `./server 5500`), nhập trực tiếp từng chuỗi vào dấu nhắc `Enter string: `:

| Test ID | Chuỗi nhập vào Client | Kết quả hiển thị mong đợi | Giải thích |
|---|---|---|---|
| **TEST 3** | `1ab23c` | `123`<br>`abc` | Dòng 1: chữ số (`iov[0]`), Dòng 2: chữ cái (`iov[1]`) |
| **TEST 4** | `123` | `123` | Chỉ có chữ số (`iov[1]` rỗng nên không in dòng trống) |
| **TEST 5** | `abc` | `abc` | Chỉ có chữ cái (`iov[0]` rỗng nên không in dòng trống) |
| **TEST 6** | `123abc#` | `Error` | Chứa ký tự đặc biệt `#` |
| **TEST 7** | *(Nhấn `Enter` ngay — xâu rỗng)* | `Bye.` | Client thoát vòng lặp và đóng kết nối sạch sẽ |

#### TEST 8: Các ca biên (Chữ hoa, số `0`, ký tự khoảng trắng, xâu đơn)
Khởi động lại `./client 127.0.0.1 5500` và nhập lần lượt:
- `Z9` -> In ra `9` và `Z` (hỗ trợ cả chữ in hoa).
- `0` -> In ra `0`.
- `a` -> In ra `a`.
- `ab cd` -> In ra `Error` (dấu cách không phải chữ cái hay chữ số).
- Nhấn `Enter` (rỗng) -> `Bye.`

> **Mẹo chạy nhanh toàn bộ TEST 3 -> TEST 8 bằng 1 dòng lệnh pipe trên Terminal:**
> ```bash
> printf '1ab23c\n123\nabc\n123abc#\nZ9\n0\na\nab cd\n\n' | ./client 127.0.0.1 5500
> ```

#### TEST 9: Xâu quá dài vượt ngưỡng buffer (> 511 ký tự)
Tại Terminal 2:
```bash
python3 -c "print('a1'*300)" | ./client 127.0.0.1 5500
```
- Chuỗi 600 ký tự vượt quá giới hạn `511` ký tự của 1 slot: Client báo `Error: Input exceeds 511 characters.`, dọn sạch phần thừa trong `stdin` và không làm crash Server hay Client.

#### TEST 10: Nhiều Client kết nối đồng thời (Kiểm chứng Non-blocking + `poll()`)
1. Mở **Terminal 2**: chạy `./client 127.0.0.1 5500`, **giữ nguyên ở dấu nhắc `Enter string: `** (không nhập gì để treo).
2. Mở **Terminal 3**: chạy `./client 127.0.0.1 5500`, nhập `9x8y` -> Terminal 3 nhận ngay `98` và `xy` mà không hề bị Terminal 2 làm nghẽn!
3. Quay lại **Terminal 2**, nhập `hello2026` -> Terminal 2 nhận ngay `2026` và `hello`.
4. Nhấn `Enter` ở cả 2 Terminal để đóng kết nối. Quan sát **Terminal 1 (Server)** thấy log `[+] Client connected` và `[-] Client disconnected` sạch sẽ cho từng `fd`.

---

## 5. HƯỚNG DẪN CHI TIẾT DEMO PROJECT KÈM WIRESHARK

Phần này giúp bạn trình bày trực quan với giảng viên các cơ chế cốt lõi của bài làm ngay trên gói tin mạng thực tế bằng **Wireshark**.

### 5.1. Chuẩn bị bắt gói tin trên WSL Kali Linux / Windows
- **Trường hợp chạy Wireshark trực tiếp trên Kali Linux (WSLg / GUI):**
  1. Mở Wireshark: `sudo wireshark &` (hoặc mở từ menu Kali).
  2. Chọn giao diện mạng **Loopback: `lo`** (vì Client kết nối tới `127.0.0.1`).
  3. Tại ô **Display Filter**, gõ chính xác:
     ```text
     tcp.port == 5500
     ```
     và nhấn `Enter`.
- *(Mẹo nếu dùng `tshark` / `tcpdump` trên terminal WSL để lưu file `.pcapng` rồi mở bằng Wireshark trên Windows):*
  ```bash
  sudo tcpdump -i lo -w week10_demo.pcap tcp port 5500
  ```
  Sau khi chạy test xong, nhấn `Ctrl+C` ở `tcpdump` rồi mở file `week10_demo.pcap` bằng Wireshark trên Windows.

---

### 5.2. Kịch bản Demo 5 Điểm Đắt Giá trên Wireshark

Thực hiện phiên demo chuẩn sau khi Wireshark đang bắt gói:
1. Bật `./server 5500` ở Terminal 1.
2. Bật `./client 127.0.0.1 5500` ở Terminal 2.
3. Nhập `1ab23c` -> nhấn `Enter`.
4. Nhập `123abc#` -> nhấn `Enter`.
5. Nhấn `Enter` (xâu rỗng) để thoát Client.

Bây giờ trên màn hình Wireshark (đang lọc `tcp.port == 5500`), bạn chỉ vào từng nhóm gói tin theo đúng thứ tự sau để giải trình:

#### Điểm 1: Bắt tay 3 bước TCP (3-Way Handshake)
- **Các gói tin:** 3 dòng đầu tiên `[SYN]`, `[SYN, ACK]`, `[ACK]` giữa cổng ngẫu nhiên của Client và cổng `5500` của Server.
- **Giải trình:** Xác nhận kết nối TCP hướng kết nối đã được thiết lập thành công trước khi trao đổi dữ liệu.

#### Điểm 2: Gói tin Request từ Client -> Server
- **Gói tin:** `[PSH, ACK]` từ Client -> Server (`Len = 7`).
- **Cách soi:** Bấm vào gói tin -> Mở phần **Data** (hoặc **TCP payload**) ở khung dưới cùng.
- **Thấy gì:** Chuỗi ASCII `1ab23c.` (hex: `31 61 62 32 33 63 0a` — gồm `1ab23c` kèm ký tự xuống dòng `0x0a`).

#### Điểm 3: Chứng minh `writev()` gửi đồng thời 2 xâu trong CÙNG 1 TCP Segment (Quan trọng nhất!)
- **Gói tin:** Ngay sau gói Request là **DUY NHẤT 1 gói `[PSH, ACK]`** từ Server (`5500`) -> Client với **`Len = 1024`**.
- **Giải trình với giảng viên:**
  - Nếu code dùng 2 lệnh `send()` riêng lẻ, trên Wireshark có thể xuất hiện 2 gói tin tách biệt. Ở đây Server dùng **`writev(fd, iov, 2)`**, truyền đồng thời 2 buffer `iov[0]` (512 bytes) và `iov[1]` (512 bytes) xuống kernel trong **1 syscall duy nhất**, nên TCP đóng gói trọn vẹn cả 2 xâu vào **1 segment 1024 bytes**.
- **Cách soi trực tiếp 2 buffer trong khung Packet Bytes (Hex/ASCII) của Wireshark:**
  - Tại **Offset `0x0000`** (512 byte đầu = `iov[0]`): Thấy ngay hex `31 32 33 00 ...` tương ứng chuỗi **`123`** (phần còn lại được đệm `00` cho đủ 512 bytes).
  - Cuộn xuống **Offset `0x0200`** (byte thứ 512 trở đi = `iov[1]`): Thấy ngay hex `61 62 63 00 ...` tương ứng chuỗi **`abc`**!
  - Phía Client gọi **`readv(fd, iov, 2)`** đọc đúng 1024 bytes này: 512 byte từ `0x0000` tự động rơi vào biến `digits`, 512 byte từ `0x0200` tự động rơi vào biến `letters`.

#### Điểm 4: Gói tin Báo lỗi (`Error`) khi có ký tự đặc biệt
- **Các gói tin kế tiếp:**
  - Client -> Server: `[PSH, ACK]` (`Len = 8`), payload: `123abc#` (`31 62 63 ... 23 0a`).
  - Server -> Client: `[PSH, ACK]` (`Len = 1024`).
- **Cách soi:** Tại **Offset `0x0000`** (`iov[0]`) hiển thị chuỗi **`Error`** (`45 72 72 6f 72 00 ...`), còn **Offset `0x0200`** (`iov[1]`) toàn bộ là byte `00` (xâu rỗng).

#### Điểm 5: Đóng kết nối sạch sẽ khi nhập xâu rỗng (`FIN`)
- **Các gói tin cuối:** Client gửi `[FIN, ACK]` tới cổng `5500` -> Server đáp trả `[FIN, ACK]` -> `[ACK]`.
- **Giải trình:** Khi người dùng nhấn `Enter` với xâu rỗng, Client thoát vòng lặp và đóng socket; Server qua `poll()` nhận biết `recv() == 0` (hoặc `POLLHUP`) và thu dọn phiên kết nối sạch sẽ.
