#pragma once

/// <summary>Port-only (Redux HD): what a box's line of text, or a line of a list, is: plain, or what is wrong.</summary>
enum class FindingTone
{
    /// <summary>Nothing is wrong: the text alone.</summary>
    Plain,
    Mistake,
    /// <summary>It stops nothing: the text is quieter.</summary>
    Warning,
};
