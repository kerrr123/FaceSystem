-- ============================================================================
--  seed_acceptance.sql —— 验收基础数据（需求文档第十章 T29/T30 口径用例）
--  说明：
--    · 10 名员工（工号 1001~1010），密码统一 123456（SHA2 与程序算法一致：
--      SHA256(密码 + 盐)，盐为 32 位字符串）；
--    · 今天 8 人打卡：其中 1005、1006 迟到（is_late=1），1009、1010 缺勤；
--      刻意包含 09:00:00（不算迟到）与 09:00:01（算迟到）两个边界；
--    · 另外补几条历史记录，用于验证“全部记录”查询与 Excel 导出；
--    · 1009 的 must_change_pwd=1，用于验证首次登录强制改密（T05）。
--  执行：mysql -uroot -p*** --default-character-set=utf8mb4 face_attendance < seed_acceptance.sql
-- ============================================================================
USE face_attendance;

DELETE FROM face_sample;
DELETE FROM attendance;
DELETE FROM employee;

-- 验收数据统一使用同一个盐值（仅为便于核对；真实运行由程序为每个账号随机生成）
SET @salt = 'acceptsalt0123456789abcdefghijkl';
SET @hash = SHA2(CONCAT('123456', @salt), 256);

-- created_at 显式设为入职日期：表示这些员工“在那时就已经在系统里”，
-- 这样查询历史日期（T29/T30 口径）时，历史当天已存在的员工才计入应到。
INSERT INTO employee (emp_no, name, gender, birth_date, hire_date, department,
                      password_hash, salt, must_change_pwd, created_at) VALUES
('1001', '张伟', 1, '1990-03-15', '2020-06-01', '研发部', @hash, @salt, 0, '2020-06-01 09:00:00'),
('1002', '王芳', 0, '1995-07-22', '2021-09-15', '市场部', @hash, @salt, 0, '2021-09-15 09:00:00'),
('1003', '李娜', 0, '1998-01-09', '2022-03-01', '人事部', @hash, @salt, 0, '2022-03-01 09:00:00'),
('1004', '刘洋', 1, '1988-11-30', '2018-05-20', '研发部', @hash, @salt, 0, '2018-05-20 09:00:00'),
('1005', '陈静', 0, '1996-04-18', '2023-02-10', '财务部', @hash, @salt, 0, '2023-02-10 09:00:00'),
('1006', '杨帆', 1, '1992-08-08', '2019-07-01', '研发部', @hash, @salt, 0, '2019-07-01 09:00:00'),
('1007', '赵磊', 1, '2000-02-14', '2024-01-08', '客服部', @hash, @salt, 0, '2024-01-08 09:00:00'),
('1008', '黄敏', 0, '1997-09-25', '2023-11-06', '行政部', @hash, @salt, 0, '2023-11-06 09:00:00'),
('1009', '周杰', 1, '1994-12-03', '2021-04-12', '市场部', @hash, @salt, 1, '2021-04-12 09:00:00'),
('1010', '吴雪', 0, '1999-06-11', '2024-08-19', '人事部', @hash, @salt, 0, '2024-08-19 09:00:00');

-- 今天的打卡：8 人实到（6 正常 + 2 迟到），1009/1010 缺勤
INSERT INTO attendance (emp_no, check_time, is_late) VALUES
('1001', CONCAT(CURDATE(), ' 08:45:12'), 0),
('1002', CONCAT(CURDATE(), ' 08:52:30'), 0),
('1003', CONCAT(CURDATE(), ' 08:58:05'), 0),
('1004', CONCAT(CURDATE(), ' 09:00:00'), 0),   -- 边界：09:00:00 整不算迟到
('1005', CONCAT(CURDATE(), ' 09:00:01'), 1),   -- 边界：09:00:01 算迟到
('1006', CONCAT(CURDATE(), ' 09:12:44'), 1),
('1007', CONCAT(CURDATE(), ' 08:30:00'), 0),
('1008', CONCAT(CURDATE(), ' 08:59:59'), 0);

-- 历史记录（昨天、前天），用于“全部记录”查询与导出
INSERT INTO attendance (emp_no, check_time, is_late) VALUES
('1001', CONCAT(DATE_SUB(CURDATE(), INTERVAL 1 DAY), ' 08:47:33'), 0),
('1002', CONCAT(DATE_SUB(CURDATE(), INTERVAL 1 DAY), ' 09:03:10'), 1),
('1003', CONCAT(DATE_SUB(CURDATE(), INTERVAL 1 DAY), ' 08:55:02'), 0),
('1004', CONCAT(DATE_SUB(CURDATE(), INTERVAL 1 DAY), ' 08:41:19'), 0),
('1005', CONCAT(DATE_SUB(CURDATE(), INTERVAL 1 DAY), ' 09:20:45'), 1),
('1006', CONCAT(DATE_SUB(CURDATE(), INTERVAL 2 DAY), ' 08:38:07'), 0),
('1007', CONCAT(DATE_SUB(CURDATE(), INTERVAL 2 DAY), ' 08:59:59'), 0),
('1008', CONCAT(DATE_SUB(CURDATE(), INTERVAL 2 DAY), ' 09:00:00'), 0);
