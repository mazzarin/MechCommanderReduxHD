#pragma once

#include <functional>

/// <summary>
/// Says <paramref name="text"/> in a message box, as a save says what it couldn't write or warns of; says nothing while
/// a <see cref="QuietSave"/> lives.
/// </summary>
void SayOfSave(const CString& text);

/// <summary>Shows a message of a save's box, or keeps it while <see cref="SayAfter"/> does its work.</summary>
void ShowOfSave(const CString& text, const CString& caption, UINT style);

/// <summary>
/// Does <paramref name="work"/>, a save's while it holds the missions' database, and then shows what it had to say: a box
/// that waits for an answer would keep the map command and other editors from the database. In another's work, that one
/// shows it.
/// </summary>
/// <returns>What <paramref name="work"/> returned.</returns>
bool SayAfter(const std::function<bool()>& work);

/// <summary>While it lives, a save says nothing (<see cref="SayOfSave"/>): the recovery copy's.</summary>
class QuietSave
{
public:
    QuietSave();
    ~QuietSave();
    QuietSave(const QuietSave&) = delete;
    QuietSave& operator=(const QuietSave&) = delete;
};
