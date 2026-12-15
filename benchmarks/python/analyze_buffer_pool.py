import pandas as pd
import matplotlib.pyplot as plt
from pathlib import Path

RESULT_FILES = {
    "sequential": Path(
        "benchmarks/results/sequential_buffer_pool_results.csv"
    ),
    "hot-cold": Path(
        "benchmarks/results/hot-cold_buffer_pool_results.csv"
    ),
    "random": Path(
        "benchmarks/results/random_buffer_pool_results.csv"
    ),
}


def build_summary(df: pd.DataFrame) -> pd.DataFrame:
    return (
        df.groupby([
            "num_pages",
            "buffer_size",
        ])
        .agg(
            hit_rate=("hit_rate", "mean"),
            hit_rate_std=("hit_rate", "std"),
            evictions=("evictions", "mean"),
            median_elapsed_us=("elapsed_us", "median"),
        )
        .reset_index()
    )


def compare_random_hit_rates(
    summary: pd.DataFrame,
) -> pd.DataFrame:
    comparison = summary.copy()

    comparison["expected_hit_rate"] = (
        comparison["buffer_size"]
        / comparison["num_pages"]
    ).clip(upper=1.0)

    comparison["hit_rate_error"] = (
        comparison["hit_rate"]
        - comparison["expected_hit_rate"]
    )

    return comparison


def plot_heatmap(
    summary: pd.DataFrame,
    title: str,
    metric: str = "hit_rate",
    colorbar_label: str = "Hit Rate",
    vmin: float = 0.0,
    vmax: float = 1.0,
    cmap: str = "viridis",
    annotation_format: str = ".2f",
) -> None:
    matrix = summary.pivot(
        index="buffer_size",
        columns="num_pages",
        values=metric,
    )

    fig, ax = plt.subplots(figsize=(8, 6))

    image = ax.imshow(
        matrix.to_numpy(dtype=float),
        aspect="auto",
        origin="lower",
        vmin=vmin,
        vmax=vmax,
        cmap=cmap,
        interpolation="nearest",
    )

    fig.colorbar(
        image,
        ax=ax,
        label=colorbar_label,
    )

    ax.set_xticks(
        range(len(matrix.columns)),
        matrix.columns.tolist(),
    )

    ax.set_yticks(
        range(len(matrix.index)),
        matrix.index.tolist(),
    )

    ax.set_xticks(
        [
            x - 0.5
            for x in range(1, len(matrix.columns))
        ],
        minor=True,
    )

    ax.set_yticks(
        [
            y - 0.5
            for y in range(1, len(matrix.index))
        ],
        minor=True,
    )

    ax.grid(
        which="minor",
        linewidth=1,
    )

    ax.tick_params(
        which="minor",
        bottom=False,
        left=False,
    )

    for row in range(len(matrix.index)):
        for col in range(len(matrix.columns)):
            value = matrix.iloc[row, col]

            ax.text(
                col,
                row,
                format(value, annotation_format),
                ha="center",
                va="center",
            )

    ax.set_xlabel("Working Set Size (pages)")
    ax.set_ylabel("Buffer Size (frames)")
    ax.set_title(title)

    fig.tight_layout()

    plt.show()
    plt.close(fig)


def get_workload_title(
    workload: str,
    df: pd.DataFrame,
) -> str:
    if workload == "sequential":
        return "CLOCK — Sequential Workload Hit Rate"

    elif workload == "hot-cold":
        hot_fraction = df["hot_fraction"].iloc[0]
        hot_probability = df["hot_probability"].iloc[0]

        return (
            "CLOCK — Hot/Cold Workload Hit Rate\n"
            f"{hot_fraction:.0%} Configured Hot Fraction / "
            f"{hot_probability:.0%} Hot Access Probability"
        )

    elif workload == "random":
        return "CLOCK — Uniform Random Workload Hit Rate"

    else:
        return f"CLOCK — {workload} Hit Rate"


def main() -> None:
    for workload, path in RESULT_FILES.items():
        df = pd.read_csv(path)

        summary = build_summary(df)

        print()
        print(f"=== {workload} ===")
        print(summary.to_string(index=False))

        title = get_workload_title(workload, df)

        plot_heatmap(
            summary,
            title,
        )

        if workload == "random":
            comparison = compare_random_hit_rates(summary)

            print()
            print("=== Random Workload: Theory vs Experiment ===")

            print(
                comparison[
                    [
                        "num_pages",
                        "buffer_size",
                        "hit_rate",
                        "hit_rate_std",
                        "expected_hit_rate",
                        "hit_rate_error",
                    ]
                ].to_string(index=False)
            )

            plot_heatmap(
                comparison,
                "Uniform Random — Theoretical Hit Rate",
                metric="expected_hit_rate",
            )

            max_error = max(
                comparison["hit_rate_error"].abs().max(),
                0.000001,
            )

            plot_heatmap(
                comparison,
                "Uniform Random — Measured vs Theoretical Error",
                metric="hit_rate_error",
                colorbar_label="Hit Rate Difference",
                vmin=-max_error,
                vmax=max_error,
                cmap="RdBu_r",
                annotation_format="+.4f",
            )


if __name__ == "__main__":
    main()