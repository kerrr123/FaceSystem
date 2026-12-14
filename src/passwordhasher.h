#ifndef PASSWORDHASHER_H
#define PASSWORDHASHER_H

#include <QString>

// ============================================================================
//  PasswordHasher —— 密码加盐哈希工具（需求文档 2.4 密码安全 / F01、F07）
//  存储规则：每个账号一把 32 位随机 salt，库里只保存 SHA256(密码 + 盐) 的十六进制串，
//            绝不明文落库；校验时用同一算法重算后比对。
//  接口：
//    · makeSalt()       —— 生成 32 位随机盐（新建账号 / 重置密码 / 老库补密码时使用）
//    · hashPassword()   —— 计算 SHA-256(密码 + 盐) 的十六进制字符串
//    · verifyPassword() —— 校验明文密码；盐或哈希为空时一律返回 false
//                          （对应需求 2.6：未设置密码的账号不可登录）
//  使用方：databasemanageraccount.cpp（登录与改密）、databasemanager.cpp（补默认密码）、
//          演示数据生成。
// ============================================================================
namespace PasswordHasher {

// 生成 32 位随机盐（大小写字母 + 数字），用于新账号或重置密码
QString makeSalt();

// 计算 SHA-256(密码 + 盐) 的十六进制小写字符串
// password : 明文密码；salt : 该账号的盐值
QString hashPassword(const QString &password, const QString &salt);

// 校验明文密码是否与库中的哈希匹配
// password : 用户输入的明文；salt/hash : 库中该账号的盐与哈希
// 返回 true 表示密码正确（盐或哈希为空时一律返回 false，即“未设置密码不可登录”）
bool verifyPassword(const QString &password, const QString &salt, const QString &hash);

} // namespace PasswordHasher

#endif // PASSWORDHASHER_H
